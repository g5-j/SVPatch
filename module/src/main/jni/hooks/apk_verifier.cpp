/*
 * APK Verifier Hooks — native port of CorePatch's StrictJarVerifierHook,
 * SigningDetailsHook and KeySetManagerServiceHook (GPL-2.0, LSPosed/CorePatch).
 *
 * Installed in system_server only. Supports Android 8-16+ (API 26-36).
 */

#include <jni.h>
#include <android/log.h>

#include "hook_utils.h"
#include "hooks.h"

#define LOG_TAG "SVPatch-ApkVerify"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using namespace hooks;
using namespace svlsplant;

namespace {

// CertCapabilities.INSTALLED_DATA == 4, CertCapabilities.ROLLBACK == 16.
// PERMISSION (4) handling must stay intact or signature-protected permissions
// would leak to re-signed packages.
constexpr jint kCapPermission = 4;
constexpr jint kCapRollback = 16;

jint UnboxInt(JNIEnv *env, jobject boxed) {
    if (!boxed) return 0;
    jclass integer_cls = svutil::FindClassSafe(env, "java/lang/Integer");
    if (!integer_cls) return 0;
    jmethodID int_value = env->GetMethodID(integer_cls, "intValue", "()I");
    jint v = int_value ? env->CallIntMethod(boxed, int_value) : 0;
    svutil::ClearIfNeeded(env);
    env->DeleteLocalRef(integer_cls);
    return v;
}

bool LastParamIsInt(JNIEnv *env, jobject method) {
    jobjectArray types = svutil::ParameterTypes(env, method);
    if (!types || svutil::ClearIfNeeded(env)) return false;
    jsize n = env->GetArrayLength(types);
    bool ok = false;
    if (n > 0) {
        auto last = static_cast<jclass>(env->GetObjectArrayElement(types, n - 1));
        auto int_cls = static_cast<jclass>(env->FindClass("int"));
        ok = last && int_cls && env->IsSameObject(last, int_cls) == JNI_TRUE;
        if (last) env->DeleteLocalRef(last);
        if (int_cls) env->DeleteLocalRef(int_cls);
    }
    env->DeleteLocalRef(types);
    return ok;
}

// ---------------------------------------------------------------------------
// Handlers
// ---------------------------------------------------------------------------

// StrictJarVerifier.verify(...) — the actual JAR entry digest verification
jobject onJarVerify(JNIEnv *env, jobjectArray args) {
    if (!g_config.bypass_signature_verification) {
        return svlsplant::callOriginal(env, args);
    }
    return svlsplant::boxBoolean(env, JNI_TRUE);
}

// StrictJarFile.<init>: after construction, disable signature scheme rollback
// protections so v1-only APKs are still accepted.
jobject onJarVerifierInit(JNIEnv *env, jobjectArray args) {
    jobject thiz = env->GetObjectArrayElement(args, 0);
    jobject result = svlsplant::callOriginal(env, args);
    if (!g_config.bypass_signature_verification || !thiz || env->ExceptionCheck()) {
        return result;
    }

    jclass cls = env->GetObjectClass(thiz);
    jfieldID field = env->GetFieldID(cls, "signatureSchemeRollbackProtectionsEnforced", "Z");
    if (field) {
        env->SetBooleanField(thiz, field, JNI_FALSE);
    } else {
        svutil::ClearIfNeeded(env);
    }
    env->DeleteLocalRef(cls);
    return result;
}

// SigningDetails.checkCapability(oldDetails, flags) /
// checkCapabilityRecover(oldDetails, flags)
jobject onCheckCapability(JNIEnv *env, jobjectArray args) {
    if (!g_config.bypass_digest_check) {
        return svlsplant::callOriginal(env, args);
    }
    jint flags = UnboxInt(env, env->GetObjectArrayElement(args, 2));
    if (flags != kCapPermission && flags != kCapRollback) {
        return svlsplant::boxBoolean(env, JNI_TRUE);
    }
    return svlsplant::callOriginal(env, args);
}

// KeySetManagerService.shouldCheckUpgradeKeySetLocked /
// checkUpgradeKeySetLocked — force upgrade key-set checks to pass
jobject onKeySetCheck(JNIEnv *env, jobjectArray args) {
    if (!g_config.bypass_digest_check) {
        return svlsplant::callOriginal(env, args);
    }
    return svlsplant::boxBoolean(env, JNI_TRUE);
}

} // namespace

namespace hooks {

void initApkVerifierHooks(JNIEnv *env, int api_level) {
    LOGI("Initializing APK verifier hooks for API %d...", api_level);

    // --- StrictJarVerifier digest checks ---
    jclass sjv = svutil::FindClassSafe(env, "android/util/jar/StrictJarVerifier");
    if (sjv) {
        svlsplant::registerHandler(JAR_VERIFY, onJarVerify);
        int n = svutil::HookAllNamed(
            env, JAR_VERIFY, 1, sjv, "verify", [](JNIEnv *e, jobject m) {
                // only the boolean-returning overload
                return !svutil::IsVoidReturn(e, m);
            });
        if (n > 0) {
            LOGI("hooked StrictJarVerifier.verify");
        } else {
            LOGW("failed to hook StrictJarVerifier.verify");
        }

        svlsplant::registerHandler(JAR_VERIFY_MESSAGE_DIGEST, onJarVerify);
        n = svutil::HookAllNamed(env, JAR_VERIFY_MESSAGE_DIGEST, 1, sjv,
                                 "verifyMessageDigest");
        if (n > 0) LOGI("hooked StrictJarVerifier.verifyMessageDigest");

        // constructors: run original then clear rollback protection flag
        jobjectArray ctors = svutil::DeclaredConstructors(env, sjv);
        if (ctors && !svutil::ClearIfNeeded(env)) {
            svlsplant::registerHandler(JAR_STRICT_INIT, onJarVerifierInit);
            jsize count = env->GetArrayLength(ctors);
            int hooked = 0;
            const int max_slots = JAR_STRICT_INIT_END - JAR_STRICT_INIT + 1;
            for (jsize i = 0; i < count && hooked < max_slots; ++i) {
                jobject c = env->GetObjectArrayElement(ctors, i);
                int slot = JAR_STRICT_INIT + hooked;
                if (c && svlsplant::slotFree(static_cast<svlsplant::HookId>(slot))) {
                    if (svlsplant::hookReflected(
                            env, static_cast<svlsplant::HookId>(slot), c, false)) {
                        ++hooked;
                    } else {
                        svutil::ClearIfNeeded(env);
                    }
                }
                if (c) env->DeleteLocalRef(c);
            }
            if (hooked > 0) LOGI("hooked %d StrictJarVerifier constructors", hooked);
            env->DeleteLocalRef(ctors);
        }
        env->DeleteLocalRef(sjv);
    } else {
        LOGW("StrictJarVerifier not found");
    }

    // --- SigningDetails capability checks ---
    const bool t_plus = api_level >= API_TIRAMISU;
    jclass sd = svutil::FindClassSafe(env, t_plus ? "android/content/pm/SigningDetails"
                                                  : "android/content/pm/PackageParser$SigningDetails");
    if (sd) {
        for (int slot = static_cast<int>(SD_CHECK_CAPABILITY);
             slot < static_cast<int>(SD_CHECK_CAPABILITY) + 6; ++slot) {
            svlsplant::registerHandler(static_cast<svlsplant::HookId>(slot),
                                       onCheckCapability);
        }
        int n = svutil::HookAllNamed(env, SD_CHECK_CAPABILITY, 3, sd, "checkCapability",
                                     LastParamIsInt);
        if (n > 0) LOGI("hooked SigningDetails.checkCapability");
        n = svutil::HookAllNamed(env, SD_CHECK_CAPABILITY_RECOVER, 3, sd,
                                 "checkCapabilityRecover", LastParamIsInt);
        if (n > 0) LOGI("hooked SigningDetails.checkCapabilityRecover");
        env->DeleteLocalRef(sd);
    } else {
        LOGE("SigningDetails not found");
    }

    // --- KeySetManagerService ---
    jclass ksm = svutil::FindClassSafe(env, "com/android/server/pm/KeySetManagerService");
    if (ksm) {
        svlsplant::registerHandler(KEYSET_SHOULD_CHECK, onKeySetCheck);
        svlsplant::registerHandler(KEYSET_CHECK_UPGRADE, onKeySetCheck);
        int n = svutil::HookAllNamed(env, KEYSET_SHOULD_CHECK, 1, ksm,
                                     "shouldCheckUpgradeKeySetLocked", LastParamIsInt);
        if (n > 0) LOGI("hooked shouldCheckUpgradeKeySetLocked");
        n = svutil::HookAllNamed(env, KEYSET_CHECK_UPGRADE, 1, ksm,
                                 "checkUpgradeKeySetLocked", LastParamIsInt);
        if (n > 0) LOGI("hooked checkUpgradeKeySetLocked");
        env->DeleteLocalRef(ksm);
    }

    LOGI("APK verifier hooks initialized for API %d", api_level);
}

} // namespace hooks
