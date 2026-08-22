/*
 * PackageManagerService Hooks — native port of CorePatch's
 * PackageManagerServiceHook / PackageManagerServiceUtilsHook /
 * VerifyingSessionHook / VerificationParamsHook / AssetManagerHook
 * (GPL-2.0, LSPosed/CorePatch).
 *
 * Installed in system_server only. Supports Android 8-16+ (API 26-36).
 */

#include <jni.h>
#include <android/log.h>

#include <string>

#include "hook_utils.h"
#include "hooks.h"

#define LOG_TAG "SVPatch-PMS"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using namespace hooks;
using namespace svlsplant;

namespace {

constexpr jint kInstallDisableVerification = 0x00080000;

// ---------------------------------------------------------------------------
// Handlers
// ---------------------------------------------------------------------------

// PackageManagerServiceUtils.verifySignatures — skipping the original body
// prevents INSTALL_FAILED_UPDATE_INCOMPATIBLE from signature comparison.
jobject onVerifySignatures(JNIEnv *env, jobjectArray /*args*/) {
    return svlsplant::boxBoolean(env, JNI_FALSE);
}

jobject onIsVerificationEnabled(JNIEnv *env, jobjectArray args) {
    if (!g_config.disable_verification_agent) {
        return svlsplant::callOriginal(env, args);
    }
    return svlsplant::boxBoolean(env, JNI_FALSE);
}

// VerifyingSession.handleStartVerify — force INSTALL_DISABLE_VERIFICATION
jobject onHandleStartVerify(JNIEnv *env, jobjectArray args) {
    if (g_config.disable_verification_agent) {
        jobject thiz = env->GetObjectArrayElement(args, 0);
        if (thiz) {
            jclass cls = env->GetObjectClass(thiz);
            jfieldID flags = env->GetFieldID(cls, "mInstallFlags", "I");
            if (flags) {
                jint cur = env->GetIntField(thiz, flags);
                env->SetIntField(thiz, flags,
                                 cur | kInstallDisableVerification);
                LOGD("handleStartVerify: installFlags |= DISABLE_VERIFICATION");
            } else {
                svutil::ClearIfNeeded(env);
            }
            env->DeleteLocalRef(cls);
        }
    }
    return svlsplant::callOriginal(env, args);
}

// doesSignatureMatchForPermissions(name, pkg, userId): allow re-signed
// reinstalls of the same package when configured.
jobject onDoesSignatureMatchForPermissions(JNIEnv *env, jobjectArray args) {
    jobject original = svlsplant::callOriginal(env, args);

    bool allow =
        g_config.bypass_digest_check && g_config.use_previous_signatures;
    if (!allow || !original || env->ExceptionCheck()) return original;

    // instance method: args[0]=this, args[1]=packageName, args[2]=package
    jstring pkg_name_arg = static_cast<jstring>(env->GetObjectArrayElement(args, 1));
    jobject pkg = env->GetObjectArrayElement(args, 2);
    if (!pkg_name_arg || !pkg) return original;

    jclass cls = env->GetObjectClass(pkg);
    jmethodID get_name =
        env->GetMethodID(cls, "getPackageName", "()Ljava/lang/String;");
    if (get_name) {
        auto installed_name =
            static_cast<jstring>(env->CallObjectMethod(pkg, get_name));
        svutil::ClearIfNeeded(env);
        if (installed_name) {
            const char *a = env->GetStringUTFChars(pkg_name_arg, nullptr);
            const char *b = env->GetStringUTFChars(installed_name, nullptr);
            if (a && b && std::string(a) == b) {
                LOGI("same package overlay, allowing signature mismatch for %s", a);
                env->DeleteLocalRef(original);
                original = svlsplant::boxBoolean(env, JNI_TRUE);
            }
            if (a) env->ReleaseStringUTFChars(pkg_name_arg, a);
            if (b) env->ReleaseStringUTFChars(installed_name, b);
            env->DeleteLocalRef(installed_name);
        }
    } else {
        svutil::ClearIfNeeded(env);
    }
    env->DeleteLocalRef(cls);
    return original;
}

// AssetManager.containsAllocatedTable — accept compressed resources.arsc
jobject onContainsAllocatedTable(JNIEnv *env, jobjectArray args) {
    if (!g_config.bypass_signature_verification) {
        return svlsplant::callOriginal(env, args);
    }
    return svlsplant::boxBoolean(env, JNI_FALSE);
}

} // namespace

namespace hooks {

void initPackageManagerHooks(JNIEnv *env, int api_level) {
    LOGI("Initializing PackageManagerService hooks for API %d...", api_level);

    // --- signature comparison gate (all versions that have the method) ---
    jclass pmsu =
        svutil::FindClassSafe(env, "com/android/server/pm/PackageManagerServiceUtils");
    if (pmsu) {
        svlsplant::registerHandler(PMS_UTILS_VERIFY_SIGNATURES, onVerifySignatures);
        int n = svutil::HookAllNamed(
            env, PMS_UTILS_VERIFY_SIGNATURES, 1, pmsu, "verifySignatures",
            [](JNIEnv *e, jobject m) { return !svutil::IsVoidReturn(e, m); });
        if (n > 0) {
            LOGI("hooked PackageManagerServiceUtils.verifySignatures");
        } else {
            LOGW("failed to hook verifySignatures");
        }
        env->DeleteLocalRef(pmsu);
    }

    // --- verification agent ---
    svlsplant::registerHandler(PMS_IS_VERIFICATION_ENABLED, onIsVerificationEnabled);
    jclass pms =
        svutil::FindClassSafe(env, "com/android/server/pm/PackageManagerService");
    if (pms) {
        if (svlsplant::hookInstance(env, PMS_IS_VERIFICATION_ENABLED, pms,
                                    "isVerificationEnabled", "()Z")) {
            LOGI("hooked PackageManagerService.isVerificationEnabled");
        } else {
            svutil::ClearIfNeeded(env);
        }
        env->DeleteLocalRef(pms);
    }

    if (api_level == API_TIRAMISU) {
        svlsplant::registerHandler(VP_IS_VERIFICATION_ENABLED,
                                   onIsVerificationEnabled);
        jclass vp = svutil::FindClassSafe(env, "com/android/server/pm/VerificationParams");
        if (vp) {
            if (svlsplant::hookInstance(env, VP_IS_VERIFICATION_ENABLED, vp,
                                        "isVerificationEnabled", "()Z")) {
                LOGI("hooked VerificationParams.isVerificationEnabled");
            } else {
                svutil::ClearIfNeeded(env);
            }
            env->DeleteLocalRef(vp);
        }
    }

    if (isAtLeast(api_level, API_UPSIDE_DOWN_CAKE)) {
        svlsplant::registerHandler(VS_HANDLE_START_VERIFY, onHandleStartVerify);
        svlsplant::registerHandler(VS_IS_ADB_VERIFICATION_ENABLED,
                                   onIsVerificationEnabled);
        jclass vs = svutil::FindClassSafe(env, "com/android/server/pm/VerifyingSession");
        if (vs) {
            int n = svutil::HookAllNamed(
                env, VS_HANDLE_START_VERIFY, 1, vs, "handleStartVerify",
                [](JNIEnv *e, jobject m) { return svutil::IsVoidReturn(e, m); });
            if (n > 0) {
                LOGI("hooked VerifyingSession.handleStartVerify");
            } else {
                svutil::ClearIfNeeded(env);
                LOGW("failed to hook handleStartVerify");
            }
            n = svutil::HookAllNamed(
                env, VS_IS_ADB_VERIFICATION_ENABLED, 1, vs, "isAdbVerificationEnabled",
                [](JNIEnv *e, jobject m) { return !svutil::IsVoidReturn(e, m); });
            if (n > 0) LOGI("hooked isAdbVerificationEnabled");
            env->DeleteLocalRef(vs);
        }
    }

    // --- permission signature check ---
    for (int id = DOES_SIG_MATCH_PERMS; id <= DOES_SIG_MATCH_PERMS_END; ++id) {
        svlsplant::registerHandler(static_cast<svlsplant::HookId>(id),
                                   onDoesSignatureMatchForPermissions);
    }
    {
        const char *cls_name =
            isAtLeast(api_level, API_TIRAMISU)
                ? "com/android/server/pm/InstallPackageHelper"
                : "com/android/server/pm/PackageManagerService";
        jclass owner = svutil::FindClassSafe(env, cls_name);
        if (owner) {
            int n = svutil::HookAllNamed(env, DOES_SIG_MATCH_PERMS, 4, owner,
                                         "doesSignatureMatchForPermissions");
            if (n > 0) {
                LOGI("hooked doesSignatureMatchForPermissions (%s)", cls_name);
            } else {
                LOGW("failed to hook doesSignatureMatchForPermissions");
            }
            env->DeleteLocalRef(owner);
        }
    }

    // --- compressed resources.arsc ---
    if (isAtLeast(api_level, API_R)) {
        svlsplant::registerHandler(CONTAINS_ALLOCATED_TABLE, onContainsAllocatedTable);
        jclass am = svutil::FindClassSafe(env, "android/content/res/AssetManager");
        if (am) {
            if (svlsplant::hookInstance(env, CONTAINS_ALLOCATED_TABLE, am,
                                        "containsAllocatedTable", "()Z")) {
                LOGI("hooked AssetManager.containsAllocatedTable");
            } else {
                svutil::ClearIfNeeded(env);
            }
            env->DeleteLocalRef(am);
        }
    }

    LOGI("PackageManagerService hooks initialized for API %d", api_level);
}

} // namespace hooks
