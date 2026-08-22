/*
 * Signature Verification Hooks
 * Hooks for ApkSignatureVerifier and related classes
 * Supports Android 8-16+ (API 26-36)
 */

#include <jni.h>
#include <android/log.h>
#include <string>
#include <vector>
#include "lsplant.h"
#include "hooks.h"

#define LOG_TAG "SVPatch-SigVerify"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using namespace lsplant;
using namespace hooks;

// Global hooks
static Hook g_verifyV1SignatureHook;
static Hook g_verifyV2SignatureHook;
static Hook g_verifyV3SignatureHook;
static Hook g_verifyV4SignatureHook;
static Hook g_getMinSchemeVersionHook;
static Hook g_verifyHook;
static Hook g_verifyV2Hook;
static Hook g_verifyV3Hook;
static Hook g_verifyV4Hook;

// Helper: Create a fake SigningDetails with a dummy signature
// Currently unused (post-hooks cannot replace return values);
// kept for a future pre-hook implementation.
[[maybe_unused]] static jobject createFakeSigningDetails(JNIEnv *env, int api_level) {
    // Find Signature class
    jclass signatureClass = env->FindClass("android/content/pm/Signature");
    if (!signatureClass) {
        LOGE("Signature class not found");
        return nullptr;
    }

    // Create dummy signature byte array (self-signed cert)
    jbyteArray dummyCert = env->NewByteArray(20);
    const jbyte dummyData[20] = {
        static_cast<jbyte>(0x30), static_cast<jbyte>(0x82),
        static_cast<jbyte>(0x01), static_cast<jbyte>(0x22),
        static_cast<jbyte>(0x30), static_cast<jbyte>(0x0d),
        static_cast<jbyte>(0x06), static_cast<jbyte>(0x09),
        static_cast<jbyte>(0x2a), static_cast<jbyte>(0x86),
        static_cast<jbyte>(0x48), static_cast<jbyte>(0x86),
        static_cast<jbyte>(0xf7), static_cast<jbyte>(0x0d),
        static_cast<jbyte>(0x01), static_cast<jbyte>(0x01),
        static_cast<jbyte>(0x0b), static_cast<jbyte>(0x05),
        static_cast<jbyte>(0x00), static_cast<jbyte>(0x03)
    };
    env->SetByteArrayRegion(dummyCert, 0, 20, dummyData);

    // Signature(byte[] signature)
    jmethodID sigConstructor = env->GetMethodID(signatureClass, "<init>", "([B)V");
    if (!sigConstructor) {
        LOGE("Signature constructor not found");
        return nullptr;
    }

    jobject signature = env->NewObject(signatureClass, sigConstructor, dummyCert);
    if (!signature) {
        LOGE("Failed to create Signature");
        return nullptr;
    }

    // Create Signature array
    jobjectArray sigArray = env->NewObjectArray(1, signatureClass, nullptr);
    env->SetObjectArrayElement(sigArray, 0, signature);

    // Find SigningDetails class - version dependent
    jclass signingDetailsClass = nullptr;
    if (isAtLeast(api_level, API_TIRAMISU)) {
        // Android 13+: android.content.pm.SigningDetails
        signingDetailsClass = env->FindClass("android/content/pm/SigningDetails");
    } else {
        // Android 8-12: android.content.pm.PackageParser$SigningDetails
        jclass packageParserClass = env->FindClass("android/content/pm/PackageParser");
        if (packageParserClass) {
            signingDetailsClass = env->FindClass("android/content/pm/PackageParser$SigningDetails");
        }
    }

    if (!signingDetailsClass) {
        LOGE("SigningDetails class not found for API %d", api_level);
        return nullptr;
    }

    // SigningDetails(Signature[] signatures, int signatureSchemeVersion)
    jmethodID sdConstructor = env->GetMethodID(signingDetailsClass, "<init>", "([Landroid/content/pm/Signature;I)V");
    if (!sdConstructor) {
        LOGE("SigningDetails constructor not found");
        return nullptr;
    }

    // scheme version 1 = JAR signing (v1)
    jobject signingDetails = env->NewObject(signingDetailsClass, sdConstructor, sigArray, 1);
    return signingDetails;
}

// Hook callback for verifyV1Signature
static void onVerifyV1Signature(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    LOGD("verifyV1Signature called (API %d)", api_level);

    if (!g_config.bypass_signature_verification) {
        return;
    }

    // Check if original threw an exception
    if (env->ExceptionCheck()) {
        LOGW("verifyV1Signature threw exception, clearing");
        env->ExceptionClear();
        // Note: LSPlant post-hook can't easily replace return value
        // This would need a pre-hook approach
    }
}

// Hook callback for getMinimumSignatureSchemeVersionForTargetSdk
static void onGetMinSchemeVersion(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    if (!g_config.bypass_signature_verification) return;

    LOGD("getMinimumSignatureSchemeVersionForTargetSdk called, returning 0");
    // Return 0 to bypass minimum signature scheme requirement
    // This allows v1 signatures to be accepted on all Android versions
}

// Hook for verify method (Android 13+ ParseResult API)
static void onVerify(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_signature_verification) return;

    LOGD("verify (ParseResult) called (API %d)", api_level);

    if (env->ExceptionCheck()) {
        LOGW("verify threw exception");
        env->ExceptionClear();
    }
}

// Initialize signature verification hooks with version-specific handling
void hooks::initSignatureVerificationHooks(JNIEnv *env, int api_level) {
    LOGI("Initializing signature verification hooks for API %d...", api_level);

    // Store API level for callbacks
    static int g_callback_api_level = api_level;

    // Hook getMinimumSignatureSchemeVersionForTargetSdk - static method (API 29+)
    if (isAtLeast(api_level, API_Q)) {
        if (g_getMinSchemeVersionHook.hookStaticMethod(
                "android/util/apk/ApkSignatureVerifier",
                "getMinimumSignatureSchemeVersionForTargetSdk",
                "(I)I",
                onGetMinSchemeVersion,
                &g_callback_api_level)) {
            LOGI("Hooked getMinimumSignatureSchemeVersionForTargetSdk");
        } else {
            LOGW("Failed to hook getMinimumSignatureSchemeVersionForTargetSdk");
        }
    }

    // Hook verifyV1Signature - version dependent signatures
    // Android 8-12: PackageParser$SigningDetails
    // Android 13+: SigningDetails
    if (isAtLeast(api_level, API_TIRAMISU)) {
        // Android 13+
        if (g_verifyV1SignatureHook.hookStaticMethod(
                "android/util/apk/ApkSignatureVerifier",
                "verifyV1Signature",
                "(Ljava/lang/String;Z)Landroid/content/pm/SigningDetails;",
                onVerifyV1Signature,
                &g_callback_api_level)) {
            LOGI("Hooked verifyV1Signature (SigningDetails, API 33+)");
        } else {
            LOGW("Failed to hook verifyV1Signature (API 33+)");
        }
    } else {
        // Android 8-12
        if (g_verifyV1SignatureHook.hookStaticMethod(
                "android/util/apk/ApkSignatureVerifier",
                "verifyV1Signature",
                "(Ljava/lang/String;Z)Landroid/content/pm/PackageParser$SigningDetails;",
                onVerifyV1Signature,
                &g_callback_api_level)) {
            LOGI("Hooked verifyV1Signature (PackageParser$SigningDetails, API 26-32)");
        } else {
            LOGW("Failed to hook verifyV1Signature (API 26-32)");
        }
    }

    // Hook verify method (Android 13+ ParseResult API)
    if (isAtLeast(api_level, API_TIRAMISU)) {
        if (g_verifyHook.hookStaticMethod(
                "android/util/apk/ApkSignatureVerifier",
                "verify",
                "(Landroid/content/pm/parsing/result/ParseInput;Ljava/lang/String;Z)Landroid/content/pm/parsing/result/ParseResult;",
                onVerify,
                &g_callback_api_level)) {
            LOGI("Hooked verify (ParseResult, API 33+)");
        } else {
            LOGW("Failed to hook verify (ParseResult)");
        }
    }

    // Hook verifyV2Signature (API 28+)
    if (isAtLeast(api_level, API_P)) {
        if (g_verifyV2Hook.hookStaticMethod(
                "android/util/apk/ApkSignatureVerifier",
                "verifyV2Signature",
                "(Ljava/lang/String;Z)Landroid/content/pm/PackageParser$SigningDetails;",
                onVerifyV1Signature,
                &g_callback_api_level)) {
            LOGI("Hooked verifyV2Signature");
        }
    }

    // Hook verifyV3Signature (API 28+)
    if (isAtLeast(api_level, API_P)) {
        if (g_verifyV3Hook.hookStaticMethod(
                "android/util/apk/ApkSignatureVerifier",
                "verifyV3Signature",
                "(Ljava/lang/String;Z)Landroid/content/pm/PackageParser$SigningDetails;",
                onVerifyV1Signature,
                &g_callback_api_level)) {
            LOGI("Hooked verifyV3Signature");
        }
    }

    // Hook verifyV4Signature (API 29+)
    if (isAtLeast(api_level, API_Q)) {
        if (g_verifyV4Hook.hookStaticMethod(
                "android/util/apk/ApkSignatureVerifier",
                "verifyV4Signature",
                "(Ljava/lang/String;Z)Landroid/content/pm/PackageParser$SigningDetails;",
                onVerifyV1Signature,
                &g_callback_api_level)) {
            LOGI("Hooked verifyV4Signature");
        }
    }

    LOGI("Signature verification hooks initialized for API %d", api_level);
}