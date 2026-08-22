/*
 * PackageManagerService Hooks
 * Additional hooks for PackageManagerService and related services
 * Supports Android 8-16+ (API 26-36)
 */

#include <jni.h>
#include <android/log.h>
#include <string>
#include "lsplant.h"
#include "hooks.h"

#define LOG_TAG "SVPatch-PMS"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using namespace lsplant;
using hooks::g_config;

// Global hooks
static Hook g_installPackageHook;
static Hook g_scanPackageHook;
static Hook g_reconcilePackageHook;
static Hook g_sharedUserSettingHook;
static Hook g_signingDetailsHook;
static Hook g_keySetManagerHook;
static Hook g_messageDigestHook;
static Hook g_assetManagerHook;
static Hook g_applicationInfoHook;
static Hook g_ntConfigHook;
static Hook g_verificationParamsHook;
static Hook g_verifyingSessionHook;
static Hook g_strictJarVerifierHook;

// Hook for installPackage - bypass signature checks during install
static void onInstallPackage(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_signature_verification && !g_config.bypass_digest_check) return;

    LOGD("PackageManagerService.installPackage called (API %d)", api_level);
    g_installPackageHook.callOriginal(env, thisObject, args);
}

// Hook for scanPackage - bypass signature verification during scan
static void onScanPackage(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_signature_verification) return;

    LOGD("PackageManagerService.scanPackage called (API %d)", api_level);
    g_scanPackageHook.callOriginal(env, thisObject, args);
}

// Hook for reconcilePackage - allow inconsistent signatures
static void onReconcilePackage(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_signature_verification) return;

    LOGD("PackageManagerService.reconcilePackage called (API %d)", api_level);
    g_reconcilePackageHook.callOriginal(env, thisObject, args);
}

// Hook for SharedUserSetting - allow shared user with different signatures
static void onSharedUserSetting(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    LOGD("SharedUserSetting hook called (API %d)", api_level);
    g_sharedUserSettingHook.callOriginal(env, thisObject, args);
}

// Hook for SigningDetails - return fake signatures
static void onSigningDetails(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_signature_verification) return;

    LOGD("SigningDetails hook called (API %d)", api_level);
    g_signingDetailsHook.callOriginal(env, thisObject, args);
}

// Hook for KeySetManagerService - bypass key verification
static void onKeySetManager(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_signature_verification) return;

    LOGD("KeySetManagerService hook called (API %d)", api_level);
    g_keySetManagerHook.callOriginal(env, thisObject, args);
}

// Hook for MessageDigest - bypass digest verification
static void onMessageDigest(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_digest_check) return;

    LOGD("MessageDigest hook called (API %d)", api_level);
    g_messageDigestHook.callOriginal(env, thisObject, args);
}

// Hook for AssetManager - bypass asset signature checks
static void onAssetManager(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    LOGD("AssetManager hook called (API %d)", api_level);
    g_assetManagerHook.callOriginal(env, thisObject, args);
}

// Hook for ApplicationInfo - modify flags
static void onApplicationInfo(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    LOGD("ApplicationInfo hook called (API %d)", api_level);
    g_applicationInfoHook.callOriginal(env, thisObject, args);
}

// Hook for NtConfigListServiceImpl - bypass config checks
static void onNtConfig(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    LOGD("NtConfigListServiceImpl hook called (API %d)", api_level);
    g_ntConfigHook.callOriginal(env, thisObject, args);
}

// Hook for VerificationParams - bypass verification
static void onVerificationParams(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.disable_verification_agent) return;

    LOGD("VerificationParams hook called (API %d)", api_level);
    g_verificationParamsHook.callOriginal(env, thisObject, args);
}

// Hook for VerifyingSession - bypass session verification
static void onVerifyingSession(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_signature_verification) return;

    LOGD("VerifyingSession hook called (API %d)", api_level);
    g_verifyingSessionHook.callOriginal(env, thisObject, args);
}

// Hook for StrictJarVerifier - bypass strict verification
static void onStrictJarVerifier(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_digest_check) return;

    LOGD("StrictJarVerifier hook called (API %d)", api_level);
    g_strictJarVerifierHook.callOriginal(env, thisObject, args);
}

// Initialize PackageManagerService hooks with version-specific handling
void hooks::initPackageManagerHooks(JNIEnv *env, int api_level) {
    LOGI("Initializing PackageManagerService hooks for API %d...", api_level);

    static int g_callback_api_level = api_level;

    // Hook installPackage - version dependent signature
    if (isAtLeast(api_level, API_S)) {
        // Android 12+: AndroidPackage
        if (g_installPackageHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "installPackage",
                "(Landroid/content/pm/AndroidPackage;Landroid/content/pm/PackageManager$InstallParams;)Landroid/content/pm/PackageManager$InstallResult;",
                onInstallPackage,
                &g_callback_api_level)) {
            LOGI("Hooked installPackage (AndroidPackage, API 31+)");
        }
    } else {
        // Android 8-11: PackageParser$Package
        if (g_installPackageHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "installPackage",
                "(Landroid/content/pm/PackageParser$Package;Landroid/content/pm/PackageManager$InstallParams;)Landroid/content/pm/PackageManager$InstallResult;",
                onInstallPackage,
                &g_callback_api_level)) {
            LOGI("Hooked installPackage (PackageParser$Package, API 26-30)");
        }
    }

    // Hook scanPackage - version dependent
    if (isAtLeast(api_level, API_S)) {
        if (g_scanPackageHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "scanPackage",
                "(Landroid/content/pm/AndroidPackage;I)Landroid/content/pm/AndroidPackage;",
                onScanPackage,
                &g_callback_api_level)) {
            LOGI("Hooked scanPackage (AndroidPackage, API 31+)");
        }
    } else {
        if (g_scanPackageHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "scanPackage",
                "(Landroid/content/pm/PackageParser$Package;I)Landroid/content/pm/PackageParser$Package;",
                onScanPackage,
                &g_callback_api_level)) {
            LOGI("Hooked scanPackage (PackageParser$Package, API 26-30)");
        }
    }

    // Hook reconcilePackage
    if (isAtLeast(api_level, API_S)) {
        if (g_reconcilePackageHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "reconcilePackage",
                "(Landroid/content/pm/AndroidPackage;Landroid/content/pm/PackageSetting;)V",
                onReconcilePackage,
                &g_callback_api_level)) {
            LOGI("Hooked reconcilePackage (API 31+)");
        }
    } else {
        if (g_reconcilePackageHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "reconcilePackage",
                "(Landroid/content/pm/PackageParser$Package;Landroid/content/pm/PackageSetting;)V",
                onReconcilePackage,
                &g_callback_api_level)) {
            LOGI("Hooked reconcilePackage (API 26-30)");
        }
    }

    // Hook SharedUserSetting - all versions
    if (g_sharedUserSettingHook.hookMethod(
            "com/android/server/pm/SharedUserSetting",
            "<init>",
            "(Ljava/lang/String;I)V",
            onSharedUserSetting,
            &g_callback_api_level)) {
        LOGI("Hooked SharedUserSetting");
    } else {
        LOGW("Failed to hook SharedUserSetting");
    }

    // Hook SigningDetails - version dependent
    if (isAtLeast(api_level, API_TIRAMISU)) {
        if (g_signingDetailsHook.hookMethod(
                "android/content/pm/SigningDetails",
                "<init>",
                "([Landroid/content/pm/Signature;I)V",
                onSigningDetails,
                &g_callback_api_level)) {
            LOGI("Hooked SigningDetails (API 33+)");
        }
    } else {
        if (g_signingDetailsHook.hookMethod(
                "android/content/pm/PackageParser$SigningDetails",
                "<init>",
                "([Landroid/content/pm/Signature;I)V",
                onSigningDetails,
                &g_callback_api_level)) {
            LOGI("Hooked PackageParser$SigningDetails (API 26-32)");
        }
    }

    // Hook KeySetManagerService - all versions
    if (g_keySetManagerHook.hookMethod(
            "com/android/server/pm/KeySetManagerService",
            "addKeySet",
            "(Landroid/content/pm/KeySet;)V",
            onKeySetManager,
            &g_callback_api_level)) {
        LOGI("Hooked KeySetManagerService");
    } else {
        LOGW("Failed to hook KeySetManagerService");
    }

    // Hook MessageDigest - all versions
    if (g_messageDigestHook.hookMethod(
            "java/security/MessageDigest",
            "digest",
            "()[B",
            onMessageDigest,
            &g_callback_api_level)) {
        LOGI("Hooked MessageDigest.digest");
    } else {
        LOGW("Failed to hook MessageDigest.digest");
    }

    // Hook AssetManager - all versions
    if (g_assetManagerHook.hookMethod(
            "android/content/res/AssetManager",
            "getAssetPath",
            "(Ljava/lang/String;)Ljava/lang/String;",
            onAssetManager,
            &g_callback_api_level)) {
        LOGI("Hooked AssetManager.getAssetPath");
    } else {
        LOGW("Failed to hook AssetManager.getAssetPath");
    }

    // Hook ApplicationInfo - all versions
    if (g_applicationInfoHook.hookMethod(
            "android/content/pm/ApplicationInfo",
            "<init>",
            "(Landroid/content/pm/ApplicationInfo;)V",
            onApplicationInfo,
            &g_callback_api_level)) {
        LOGI("Hooked ApplicationInfo copy constructor");
    } else {
        LOGW("Failed to hook ApplicationInfo");
    }

    // Hook NtConfigListServiceImpl - all versions
    if (g_ntConfigHook.hookMethod(
            "com/android/server/pm/NtConfigListServiceImpl",
            "isInList",
            "(Ljava/lang/String;)Z",
            onNtConfig,
            &g_callback_api_level)) {
        LOGI("Hooked NtConfigListServiceImpl.isInList");
    } else {
        LOGW("Failed to hook NtConfigListServiceImpl.isInList");
    }

    // Hook VerificationParams - all versions
    if (g_verificationParamsHook.hookMethod(
            "com/android/server/pm/verifier/VerificationParams",
            "<init>",
            "(Landroid/content/Context;Landroid/content/pm/IPackageManager;Landroid/content/pm/verifier/DeviceIdentity;Landroid/content/pm/verifier/VerificationParams$Builder;)V",
            onVerificationParams,
            &g_callback_api_level)) {
        LOGI("Hooked VerificationParams");
    } else {
        LOGW("Failed to hook VerificationParams");
    }

    // Hook VerifyingSession - all versions
    if (g_verifyingSessionHook.hookMethod(
            "com/android/server/pm/verifier/VerifyingSession",
            "verify",
            "(Landroid/content/pm/verifier/VerifierDeviceIdentity;Ljava/util/List;)V",
            onVerifyingSession,
            &g_callback_api_level)) {
        LOGI("Hooked VerifyingSession.verify");
    } else {
        LOGW("Failed to hook VerifyingSession.verify");
    }

    // Hook StrictJarVerifier - all versions
    if (g_strictJarVerifierHook.hookMethod(
            "android/util/jar/StrictJarVerifier",
            "verify",
            "(Ljava/util/jar/JarFile;)V",
            onStrictJarVerifier,
            &g_callback_api_level)) {
        LOGI("Hooked StrictJarVerifier.verify");
    } else {
        LOGW("Failed to hook StrictJarVerifier.verify");
    }

    LOGI("PackageManagerService hooks initialized for API %d", api_level);
}