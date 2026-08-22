/*
 * Downgrade Bypass Hooks — native port of CorePatch's downgrade handling in
 * PackageManagerServiceHook and PackageManagerServiceUtilsHook (GPL-2.0).
 *
 * checkDowngrade lives in PackageManagerService up to Android 12L and moved
 * to PackageManagerServiceUtils on Android 13+. Installed in system_server.
 */

#include <jni.h>
#include <android/log.h>

#include <string>

#include "hook_utils.h"
#include "hooks.h"

#define LOG_TAG "SVPatch-Downgrade"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using namespace hooks;
using namespace svlsplant;

namespace {

jobject onSkipDowngrade(JNIEnv *env, jobjectArray /*args*/) {
    // Void-returning checkDowngrade: skipping the original body removes the
    // versionCode comparison entirely.
    return nullptr;
}

jobject onSkipDowngradeBool(JNIEnv *env, jobjectArray /*args*/) {
    // Flyme-only boolean variant
    return svlsplant::boxBoolean(env, JNI_TRUE);
}

jstring ClassName(JNIEnv *env, jclass clazz) {
    jclass cls_cls = svutil::FindClassSafe(env, "java/lang/Class");
    if (!cls_cls) return nullptr;
    jmethodID mid = env->GetMethodID(cls_cls, "getName", "()Ljava/lang/String;");
    auto name = static_cast<jstring>(env->CallObjectMethod(clazz, mid));
    svutil::ClearIfNeeded(env);
    return name;
}

// OneUI-style builds inline multiple checkDowngrade overloads; only hook the
// ones whose last parameter is PackageInfoLite (CorePatch filter).
bool LastParamIsPackageInfoLite(JNIEnv *env, jobject method) {
    jobjectArray types = svutil::ParameterTypes(env, method);
    if (!types || svutil::ClearIfNeeded(env)) return false;
    jsize n = env->GetArrayLength(types);
    bool ok = false;
    if (n > 0) {
        auto last = static_cast<jclass>(env->GetObjectArrayElement(types, n - 1));
        jstring name = last ? ClassName(env, last) : nullptr;
        ok = name && svutil::JStr(env, name) == "android.content.pm.PackageInfoLite";
        if (name) env->DeleteLocalRef(name);
        if (last) env->DeleteLocalRef(last);
    }
    env->DeleteLocalRef(types);
    return ok;
}

} // namespace

namespace hooks {

void initDowngradeBypassHooks(JNIEnv *env, int api_level) {
    LOGI("Initializing downgrade bypass hooks for API %d...", api_level);

    for (int id = DOWNGRADE_VOID; id <= DOWNGRADE_VOID_END; ++id) {
        svlsplant::registerHandler(static_cast<svlsplant::HookId>(id), onSkipDowngrade);
    }
    svlsplant::registerHandler(DOWNGRADE_BOOL, onSkipDowngradeBool);

    int hooked = 0;
    if (isAtMost(api_level, API_S_V2)) {
        // void PackageManagerService.checkDowngrade(before, after)
        jclass pms = svutil::FindClassSafe(env, "com/android/server/pm/PackageManagerService");
        if (pms) {
            hooked = svutil::HookAllNamed(env, DOWNGRADE_VOID, 4, pms, "checkDowngrade",
                                          [](JNIEnv *e, jobject m) {
                                              return svutil::IsVoidReturn(e, m);
                                          });
            env->DeleteLocalRef(pms);
        }
        // Flyme 9 (Android 11): boolean-returning variant
        if (api_level == API_R) {
            jclass build = svutil::FindClassSafe(env, "android/os/Build");
            bool flyme = false;
            if (build) {
                jmethodID has_smart_bar =
                    env->GetStaticMethodID(build, "hasSmartBar", "()Z");
                if (!has_smart_bar) {
                    svutil::ClearIfNeeded(env);
                } else {
                    flyme = true;
                }
                env->DeleteLocalRef(build);
            }
            if (flyme) {
                jclass pms2 =
                    svutil::FindClassSafe(env, "com/android/server/pm/PackageManagerService");
                if (pms2) {
                    hooked += svutil::HookAllNamed(
                        env, DOWNGRADE_BOOL, 1, pms2, "checkDowngrade",
                        [](JNIEnv *e, jobject m) {
                            jclass ec = svutil::FindClassSafe(
                                e, "java/lang/reflect/Executable");
                            bool is_bool = false;
                            if (ec) {
                                jmethodID rt = e->GetMethodID(
                                    ec, "getReturnType", "()Ljava/lang/Class;");
                                auto r = rt ? static_cast<jclass>(
                                    e->CallObjectMethod(m, rt)) : nullptr;
                                auto z = static_cast<jclass>(e->FindClass("boolean"));
                                is_bool = r && z && e->IsSameObject(r, z) == JNI_TRUE;
                                if (z) e->DeleteLocalRef(z);
                                if (r) e->DeleteLocalRef(r);
                            }
                            svutil::ClearIfNeeded(e);
                            return is_bool;
                        });
                    env->DeleteLocalRef(pms2);
                }
            }
        }
    } else {
        // Android 13+: PackageManagerServiceUtils.checkDowngrade(AndroidPackage,
        // PackageInfoLite)
        jclass pmsu =
            svutil::FindClassSafe(env, "com/android/server/pm/PackageManagerServiceUtils");
        if (pmsu) {
            hooked = svutil::HookAllNamed(env, DOWNGRADE_VOID, 4, pmsu, "checkDowngrade",
                                          [](JNIEnv *e, jobject m) {
                                              return svutil::IsVoidReturn(e, m) &&
                                                     LastParamIsPackageInfoLite(e, m);
                                          });
            env->DeleteLocalRef(pmsu);
        }
    }

    if (hooked > 0) {
        LOGI("hooked %d checkDowngrade variants", hooked);
    } else {
        LOGW("failed to hook checkDowngrade");
    }

    LOGI("downgrade bypass hooks initialized for API %d", api_level);
}

} // namespace hooks
