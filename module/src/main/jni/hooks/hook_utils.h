/*
 * Shared JNI/reflection helpers used by the hook categories.
 */
#pragma once

#include <jni.h>
#include <android/log.h>

#include <string>

#include "../svpatch_lsplant.h"

namespace svutil {

using svlsplant::HookId;

// ---------------------------------------------------------------------------
// Primitive accessors
// ---------------------------------------------------------------------------

inline std::string JStr(JNIEnv *env, jstring s) {
    if (!s) return {};
    const char *c = env->GetStringUTFChars(s, nullptr);
    std::string r = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return r;
}

inline bool ClearIfNeeded(JNIEnv *env) {
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return true;
    }
    return false;
}

inline jclass FindClassSafe(JNIEnv *env, const char *name) {
    jclass c = env->FindClass(name);
    if (!c) ClearIfNeeded(env);
    return c;
}

// ---------------------------------------------------------------------------
// java.lang.reflect.Method helpers
// ---------------------------------------------------------------------------

inline jobjectArray DeclaredMethods(JNIEnv *env, jclass clazz) {
    jclass cls = FindClassSafe(env, "java/lang/Class");
    if (!cls) return nullptr;
    jmethodID mid =
        env->GetMethodID(cls, "getDeclaredMethods", "()[Ljava/lang/reflect/Method;");
    if (!mid) return nullptr;
    return static_cast<jobjectArray>(env->CallObjectMethod(clazz, mid));
}

inline std::string MethodName(JNIEnv *env, jobject method) {
    jclass mc = FindClassSafe(env, "java/lang/reflect/Method");
    if (!mc) return {};
    jmethodID mid = env->GetMethodID(mc, "getName", "()Ljava/lang/String;");
    auto name = static_cast<jstring>(env->CallObjectMethod(method, mid));
    ClearIfNeeded(env);
    return JStr(env, name);
}

// Works for both java.lang.reflect.Method and Constructor (declared on
// their common superclass Executable).
inline jint ParameterCount(JNIEnv *env, jobject executable) {
    jclass ec = FindClassSafe(env, "java/lang/reflect/Executable");
    if (!ec) return -1;
    jmethodID mid = env->GetMethodID(ec, "getParameterCount", "()I");
    jint count = env->CallIntMethod(executable, mid);
    ClearIfNeeded(env);
    return count;
}

inline jobjectArray ParameterTypes(JNIEnv *env, jobject executable) {
    jclass ec = FindClassSafe(env, "java/lang/reflect/Executable");
    if (!ec) return nullptr;
    jmethodID mid =
        env->GetMethodID(ec, "getParameterTypes", "()[Ljava/lang/Class;");
    auto types =
        static_cast<jobjectArray>(env->CallObjectMethod(executable, mid));
    ClearIfNeeded(env);
    return types;
}

inline jobjectArray DeclaredConstructors(JNIEnv *env, jclass clazz) {
    jclass cls = FindClassSafe(env, "java/lang/Class");
    if (!cls) return nullptr;
    jmethodID mid = env->GetMethodID(
        cls, "getDeclaredConstructors", "()[Ljava/lang/reflect/Constructor;");
    if (!mid) return nullptr;
    return static_cast<jobjectArray>(env->CallObjectMethod(clazz, mid));
}

inline bool IsVoidReturn(JNIEnv *env, jobject method) {
    jclass ec = FindClassSafe(env, "java/lang/reflect/Executable");
    if (!ec) return false;
    jmethodID mid = env->GetMethodID(ec, "getReturnType", "()Ljava/lang/Class;");
    auto rt = static_cast<jclass>(env->CallObjectMethod(method, mid));
    ClearIfNeeded(env);
    if (!rt) return false;
    jclass void_cls = env->FindClass("void");
    bool is_void = void_cls && env->IsSameObject(rt, void_cls) == JNI_TRUE;
    env->DeleteLocalRef(void_cls);
    env->DeleteLocalRef(rt);
    return is_void;
}

inline bool IsStaticMethod(JNIEnv *env, jobject method) {
    jclass mod = FindClassSafe(env, "java/lang/reflect/Modifier");
    jclass ec = FindClassSafe(env, "java/lang/reflect/Executable");
    if (!mod || !ec) return false;
    jmethodID get_mods = env->GetMethodID(ec, "getModifiers", "()I");
    jmethodID is_static = env->GetStaticMethodID(mod, "isStatic", "(I)Z");
    jint flags = env->CallIntMethod(method, get_mods);
    return env->CallStaticBooleanMethod(mod, is_static, flags);
}

// Invoke any zero-or-more-arg reflected method, unwrapping
// InvocationTargetException into its cause.
inline jobject InvokeAny(JNIEnv *env, jobject method, jobject thiz, jobjectArray args) {
    static jmethodID invoke_mid = nullptr;
    if (!invoke_mid) {
        jclass mc = FindClassSafe(env, "java/lang/reflect/Method");
        invoke_mid = env->GetMethodID(
            mc, "invoke", "(Ljava/lang/Object;[Ljava/lang/Object;)Ljava/lang/Object;");
    }
    jobject result = env->CallObjectMethod(method, invoke_mid, thiz, args);
    if (env->ExceptionCheck()) {
        auto thrown = env->ExceptionOccurred();
        env->ExceptionClear();
        jclass ite = FindClassSafe(env, "java/lang/reflect/InvocationTargetException");
        if (ite && env->IsInstanceOf(thrown, ite)) {
            jmethodID gt =
                env->GetMethodID(ite, "getTargetException", "()Ljava/lang/Throwable;");
            auto cause = env->CallObjectMethod(thrown, gt);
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

// ---------------------------------------------------------------------------
// Hook every declared overload named `name` that passes `filter`, allocating
// hook ids from `base` through base+max_slots-1 (for multi-overload targets).
// Returns the number of successfully installed hooks.
// ---------------------------------------------------------------------------

template <typename Filter>
inline int HookAllNamed(JNIEnv *env, svlsplant::HookId base, int max_slots, jclass clazz,
                        const char *name, Filter &&filter) {
    int count = 0;
    jobjectArray methods = DeclaredMethods(env, clazz);
    if (!methods || ClearIfNeeded(env)) return 0;
    jsize n = env->GetArrayLength(methods);
    if (env->EnsureLocalCapacity(n + 8) != JNI_OK) {
        env->DeleteLocalRef(methods);
        return 0;
    }
    for (jsize i = 0; i < n; ++i) {
        jobject m = env->GetObjectArrayElement(methods, i);
        bool match =
            m && MethodName(env, m) == name && filter(env, m);
        if (!match) {
            if (m) env->DeleteLocalRef(m);
            continue;
        }
        // find a free slot in [base, base+max_slots)
        int slot = -1;
        for (int s = static_cast<int>(base);
             s < static_cast<int>(base) + max_slots; ++s) {
            if (svlsplant::slotFree(static_cast<svlsplant::HookId>(s))) {
                slot = s;
                break;
            }
        }
        if (slot < 0) {
            __android_log_print(ANDROID_LOG_WARN, "SVPatch",
                                "no free hook slots left for %s", name);
            env->DeleteLocalRef(m);
            break;
        }
        bool statik = IsStaticMethod(env, m);
        if (svlsplant::hookReflected(env, static_cast<svlsplant::HookId>(slot), m,
                                     statik)) {
            ++count;
        }
        env->DeleteLocalRef(m);
    }
    env->DeleteLocalRef(methods);
    return count;
}

inline int HookAllNamed(JNIEnv *env, svlsplant::HookId base, int max_slots,
                        jclass clazz, const char *name) {
    return HookAllNamed(env, base, max_slots, clazz, name,
                        [](JNIEnv *, jobject) { return true; });
}

inline int HookAllNamed(JNIEnv *env, svlsplant::HookId id, jclass clazz, const char *name) {
    return HookAllNamed(env, id, 1, clazz, name);
}

// Find the first declared method named `name` with exactly `param_count`
// parameters (or any count when param_count < 0). Returns a local ref.
inline jobject FindDeclaredMethod(JNIEnv *env, jclass clazz, const char *name,
                                  int param_count) {
    jobjectArray methods = DeclaredMethods(env, clazz);
    if (!methods || ClearIfNeeded(env)) return nullptr;
    jsize n = env->GetArrayLength(methods);
    jobject found = nullptr;
    for (jsize i = 0; i < n; ++i) {
        jobject m = env->GetObjectArrayElement(methods, i);
        if (m && MethodName(env, m) == name &&
            (param_count < 0 || ParameterCount(env, m) == param_count)) {
            found = m;
            break;
        }
        if (m) env->DeleteLocalRef(m);
    }
    env->DeleteLocalRef(methods);
    return found;
}

} // namespace svutil
