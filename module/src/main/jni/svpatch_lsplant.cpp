/*
 * SVPatch — LSPlant bridge
 *
 * Wires real LSPlant v5.1 to Dobby inline hooks and an ElfImg-based libart.so
 * symbol resolver, and provides the runtime-generated callback provider class
 * used by every Java-level hook installed by this module.
 */

#include <jni.h>
#include <android/log.h>

#include <memory>
#include <mutex>
#include <string_view>

#include "dex_builder.h"
#include "dobby.h"
#include "elf_util.h"
#include "lsplant.hpp"
#include "svpatch_lsplant.h"

#define LOG_TAG "SVPatch-HookEngine"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace svlsplant {
namespace {

constexpr const char *kHookerClass = "com.svpatch.SVPHooker";

struct HookEntry {
    HookHandler handler = nullptr;
    jobject backup = nullptr; // global ref to java.lang.reflect.Method
    bool isStatic = false;
};

HookEntry g_entries[HOOK_ID_COUNT];
thread_local HookEntry *t_current = nullptr;

jclass g_hooker_class = nullptr;
jfieldID g_id_field = nullptr;
jobject g_callback_method = nullptr; // global ref, reflected "callback" method

jmethodID g_method_invoke = nullptr;

jclass g_bool_cls = nullptr;
jmethodID g_bool_valueOf = nullptr;
jclass g_int_cls = nullptr;
jmethodID g_int_valueOf = nullptr;
jclass g_long_cls = nullptr;
jmethodID g_long_valueOf = nullptr;

std::unique_ptr<SandHook::ElfImg> g_art_img;
std::once_flag g_init_flag;
bool g_init_ok = false;

// ---------------------------------------------------------------------------
// Dobby-backed inline hooks (LSPlant uses these to hook ART internals)
// ---------------------------------------------------------------------------

void *InlineHooker(void *target, void *hooker) {
    void *backup = nullptr;
    if (DobbyHook(target, hooker, &backup) != 0) {
        return nullptr;
    }
    return backup;
}

bool InlineUnhooker(void *func) { return DobbyDestroy(func) == 0; }

void *ResolveArtSymbol(std::string_view name) {
    if (!g_art_img || !g_art_img->isValid()) return nullptr;
    return g_art_img->getSymbAddress<>(name);
}

void *ResolveArtSymbolPrefix(std::string_view prefix) {
    if (!g_art_img || !g_art_img->isValid()) return nullptr;
    return g_art_img->getSymbPrefixFirstOffset<>(prefix);
}

// ---------------------------------------------------------------------------
// Native dispatcher invoked by the generated stub whenever a hooked Java
// method is called.
// ---------------------------------------------------------------------------

jobject nativeDispatch(JNIEnv *env, jclass /*clazz*/, jobject thiz, jobjectArray args) {
    jlong id = env->GetLongField(thiz, g_id_field);
    if (id < 0 || id >= HOOK_ID_COUNT) {
        LOGE("dispatch: invalid hook id %lld", static_cast<long long>(id));
        return nullptr;
    }
    HookEntry &entry = g_entries[id];
    if (!entry.handler || !entry.backup) {
        LOGE("dispatch: missing handler/backup for hook id %d", static_cast<int>(id));
        return nullptr;
    }
    t_current = &entry;
    jobject result = entry.handler(env, args);
    t_current = nullptr;
    return result;
}

JNINativeMethod kDispatchMethod{
    const_cast<char *>("dispatch"),
    const_cast<char *>("(Ljava/lang/Object;[Ljava/lang/Object;)Ljava/lang/Object;"),
    reinterpret_cast<void *>(nativeDispatch),
};

// ---------------------------------------------------------------------------
// Runtime-generated callback provider class, equivalent to:
//
//   public final class com.svpatch.SVPHooker {
//       public long id;
//       public Object callback(Object[] args) throws Throwable {
//           return dispatch(this, args);
//       }
//       private static native Object dispatch(Object thiz, Object[] args);
//   }
// ---------------------------------------------------------------------------

bool generateAndLoadHookerClass(JNIEnv *env) {
    using namespace startop::dex;

    DexBuilder dex_file;
    ClassBuilder cbuilder{dex_file.MakeClass(kHookerClass)}; // defaults to kAccPublic

    cbuilder.CreateField("id", TypeDescriptor::Long)
        .access_flags(dex::kAccPublic)
        .Encode();

    Prototype dispatch_proto{TypeDescriptor::Object,
                             {TypeDescriptor::Object, TypeDescriptor::Object.ToArray()}};
    auto dispatch_builder{cbuilder.CreateMethod("dispatch", dispatch_proto)};
    dispatch_builder.access_flags(dex::kAccPrivate | dex::kAccStatic | dex::kAccNative);
    dispatch_builder.Encode();

    Prototype callback_proto{TypeDescriptor::Object, {TypeDescriptor::Object.ToArray()}};
    auto callback_builder{cbuilder.CreateMethod("callback", callback_proto)};
    callback_builder.access_flags(dex::kAccPublic);
    auto tmp{callback_builder.AllocRegister()};
    const auto &dispatch_decl =
        dex_file.GetOrDeclareMethod(TypeDescriptor::FromClassname(kHookerClass), "dispatch",
                                    dispatch_proto);
    callback_builder.AddInstruction(Instruction::InvokeStaticObject(
        dispatch_decl.id, tmp, Value::Parameter(0), Value::Parameter(1)));
    callback_builder.BuildReturn(tmp, /*is_object=*/true);
    callback_builder.Encode();

    slicer::MemView image{dex_file.CreateImage()};

    auto buffer = env->NewDirectByteBuffer(const_cast<void *>(image.ptr()),
                                           static_cast<jlong>(image.size()));
    if (!buffer) return false;

    jclass cl_class = env->FindClass("java/lang/ClassLoader");
    jmethodID get_system_loader =
        env->GetStaticMethodID(cl_class, "getSystemClassLoader", "()Ljava/lang/ClassLoader;");
    auto system_loader = env->CallStaticObjectMethod(cl_class, get_system_loader);

    jclass loader_class = env->FindClass("dalvik/system/InMemoryDexClassLoader");
    jmethodID loader_init =
        env->GetMethodID(loader_class, "<init>", "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V");
    auto loader = env->NewObject(loader_class, loader_init, buffer, system_loader);

    jmethodID load_class =
        env->GetMethodID(cl_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    auto class_name = env->NewStringUTF(kHookerClass);
    auto clazz = static_cast<jclass>(
        env->CallObjectMethod(loader, load_class, class_name));
    env->DeleteLocalRef(class_name);

    if (!clazz || env->ExceptionCheck()) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        LOGE("failed to load %s", kHookerClass);
        return false;
    }
    if (env->RegisterNatives(clazz, &kDispatchMethod, 1) != JNI_OK) {
        env->ExceptionClear();
        LOGE("RegisterNatives failed");
        return false;
    }

    g_hooker_class = static_cast<jclass>(env->NewGlobalRef(clazz));
    g_id_field = env->GetFieldID(g_hooker_class, "id", "J");
    jmethodID callback_mid = env->GetMethodID(
        g_hooker_class, "callback", "([Ljava/lang/Object;)Ljava/lang/Object;");
    if (!g_id_field || !callback_mid) return false;
    auto reflected_cb = env->ToReflectedMethod(g_hooker_class, callback_mid, JNI_FALSE);
    g_callback_method = env->NewGlobalRef(reflected_cb);

    jclass method_class = env->FindClass("java/lang/reflect/Method");
    g_method_invoke = env->GetMethodID(
        method_class, "invoke", "(Ljava/lang/Object;[Ljava/lang/Object;)Ljava/lang/Object;");

    return g_hooker_class && g_callback_method && g_method_invoke;
}

bool installImpl(JNIEnv *env, HookId id, jclass clazz, const char *name, const char *sig,
                 bool isStatic) {
    if (!g_init_ok) return false;
    HookEntry &entry = g_entries[id];
    if (!entry.handler) {
        LOGE("install: no handler registered for hook id %d", static_cast<int>(id));
        return false;
    }

    jmethodID mid = isStatic ? env->GetStaticMethodID(clazz, name, sig)
                             : env->GetMethodID(clazz, name, sig);
    if (!mid) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        LOGW("target not found: %s %s", name, sig);
        return false;
    }

    auto reflected =
        env->ToReflectedMethod(clazz, mid, isStatic ? JNI_TRUE : JNI_FALSE);
    if (!reflected) return false;

    // AllocObject is enough: the class has no declared constructors
    auto hooker_obj = env->AllocObject(g_hooker_class);
    if (!hooker_obj) {
        env->DeleteLocalRef(reflected);
        return false;
    }
    env->SetLongField(hooker_obj, g_id_field, static_cast<jlong>(id));

    jobject backup = lsplant::Hook(env, reflected, hooker_obj, g_callback_method);
    env->DeleteLocalRef(reflected);
    env->DeleteLocalRef(hooker_obj);
    if (!backup) {
        LOGW("LSPlant hook failed: %s %s", name, sig);
        return false;
    }

    entry.backup = env->NewGlobalRef(backup);
    entry.isStatic = isStatic;
    env->DeleteLocalRef(backup);
    LOGI("hooked %s%s%s", isStatic ? "static " : "", name, sig);
    return true;
}

} // namespace

bool init(JNIEnv *env) {
    std::call_once(g_init_flag, [&] {
        g_art_img = std::make_unique<SandHook::ElfImg>("libart.so");
        if (!g_art_img->isValid()) {
            LOGE("failed to locate libart.so");
            return;
        }

        lsplant::InitInfo info{
            .inline_hooker = InlineHooker,
            .inline_unhooker = InlineUnhooker,
            .art_symbol_resolver = ResolveArtSymbol,
            .art_symbol_prefix_resolver = ResolveArtSymbolPrefix,
            .generated_class_name = "SVPHooker_",
            .generated_source_name = "SVPatch",
        };
        if (!lsplant::Init(env, info)) {
            LOGE("lsplant::Init failed");
            return;
        }

        if (!generateAndLoadHookerClass(env)) {
            LOGE("failed to build callback provider class");
            return;
        }

        g_init_ok = true;
        LOGI("hook engine ready (LSPlant v5.1 + Dobby)");
    });
    return g_init_ok;
}

void registerHandler(HookId id, HookHandler handler) {
    if (id >= 0 && id < HOOK_ID_COUNT) {
        g_entries[id].handler = handler;
    }
}

bool slotFree(HookId id) {
    if (id < 0 || id >= HOOK_ID_COUNT) return false;
    return !g_entries[id].handler && !g_entries[id].backup;
}

bool hookStatic(JNIEnv *env, HookId id, jclass clazz, const char *name, const char *sig) {
    return installImpl(env, id, clazz, name, sig, true);
}

bool hookInstance(JNIEnv *env, HookId id, jclass clazz, const char *name, const char *sig) {
    return installImpl(env, id, clazz, name, sig, false);
}

bool hookReflected(JNIEnv *env, HookId id, jobject reflected_method, bool isStatic) {
    if (!g_init_ok) return false;
    HookEntry &entry = g_entries[id];
    if (!entry.handler) {
        LOGE("install: no handler registered for hook id %d", static_cast<int>(id));
        return false;
    }

    auto hooker_obj = env->AllocObject(g_hooker_class);
    if (!hooker_obj) return false;
    env->SetLongField(hooker_obj, g_id_field, static_cast<jlong>(id));

    jobject backup = lsplant::Hook(env, reflected_method, hooker_obj, g_callback_method);
    env->DeleteLocalRef(hooker_obj);
    if (!backup) {
        LOGW("LSPlant hook failed on reflected method (hook id %d)", static_cast<int>(id));
        return false;
    }

    entry.backup = env->NewGlobalRef(backup);
    entry.isStatic = isStatic;
    env->DeleteLocalRef(backup);
    return true;
}

jobject callOriginal(JNIEnv *env, jobjectArray args) {
    HookEntry *entry = t_current;
    if (!entry || !entry->backup) {
        LOGE("callOriginal called outside of hook context");
        return nullptr;
    }

    jobject receiver = nullptr;
    jobjectArray invoke_args = args;
    if (!entry->isStatic) {
        jsize n = env->GetArrayLength(args);
        if (n > 0) {
            receiver = env->GetObjectArrayElement(args, 0);
        }
        jclass obj_class = env->FindClass("java/lang/Object");
        invoke_args = env->NewObjectArray(n > 0 ? n - 1 : 0, obj_class, nullptr);
        for (jsize i = 1; i < n; ++i) {
            auto element = env->GetObjectArrayElement(args, i);
            env->SetObjectArrayElement(invoke_args, i - 1, element);
            env->DeleteLocalRef(element);
        }
        env->DeleteLocalRef(obj_class);
    }

    jobject result =
        env->CallObjectMethod(entry->backup, g_method_invoke, receiver, invoke_args);
    if (env->ExceptionCheck()) {
        auto thrown = env->ExceptionOccurred();
        env->ExceptionClear();
        jclass ite = env->FindClass("java/lang/reflect/InvocationTargetException");
        if (ite && env->IsInstanceOf(thrown, ite)) {
            jmethodID get_target =
                env->GetMethodID(ite, "getTargetException", "()Ljava/lang/Throwable;");
            auto cause = env->CallObjectMethod(thrown, get_target);
            env->DeleteLocalRef(thrown);
            env->DeleteLocalRef(ite);
            if (cause) {
                env->Throw(static_cast<jthrowable>(cause));
                return nullptr;
            }
        }
        env->Throw(thrown);
    }
    return result;
}

jobject boxBoolean(JNIEnv *env, jboolean v) {
    if (!g_bool_valueOf) {
        jclass c = env->FindClass("java/lang/Boolean");
        g_bool_valueOf = env->GetStaticMethodID(c, "valueOf", "(Z)Ljava/lang/Boolean;");
        g_bool_cls = static_cast<jclass>(env->NewGlobalRef(c));
        env->DeleteLocalRef(c);
    }
    return env->CallStaticObjectMethod(g_bool_cls, g_bool_valueOf, v);
}

jobject boxInt(JNIEnv *env, jint v) {
    if (!g_int_valueOf) {
        jclass c = env->FindClass("java/lang/Integer");
        g_int_valueOf = env->GetStaticMethodID(c, "valueOf", "(I)Ljava/lang/Integer;");
        g_int_cls = static_cast<jclass>(env->NewGlobalRef(c));
        env->DeleteLocalRef(c);
    }
    return env->CallStaticObjectMethod(g_int_cls, g_int_valueOf, v);
}

jobject boxLong(JNIEnv *env, jlong v) {
    if (!g_long_valueOf) {
        jclass c = env->FindClass("java/lang/Long");
        g_long_valueOf = env->GetStaticMethodID(c, "valueOf", "(J)Ljava/lang/Long;");
        g_long_cls = static_cast<jclass>(env->NewGlobalRef(c));
        env->DeleteLocalRef(c);
    }
    return env->CallStaticObjectMethod(g_long_cls, g_long_valueOf, v);
}

} // namespace svlsplant
