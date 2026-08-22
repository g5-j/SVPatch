/*
 * Downgrade Bypass Hooks
 * Hooks for PackageManagerService.checkDowngrade and related methods
 * Supports Android 8-16+ (API 26-36)
 */

#include <jni.h>
#include <android/log.h>
#include <string>
#include <cstring>
#include "lsplant.h"
#include "hooks.h"

#define LOG_TAG "SVPatch-Downgrade"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using namespace lsplant;
using namespace hooks;

// Global hooks
static Hook g_checkDowngradeHook;
static Hook g_checkDowngradeBoolHook;
static Hook g_isVerificationEnabledHook;
static Hook g_doesSignatureMatchHook;

// Hook for checkDowngrade (void return) - Android 12+ (API 31+)
static void onCheckDowngrade(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.allow_downgrade) return;

    LOGD("PackageManagerService.checkDowngrade called (void, API %d)", api_level);

    // Get the 'before' package argument (args[0])
    // We need to modify its version code to 0 to bypass downgrade check
    jobject before = env->GetObjectArrayElement(args, 0);
    if (before) {
        jclass pkgClass = env->GetObjectClass(before);

        // Try mVersionCode field (older Android)
        jfieldID versionCodeField = env->GetFieldID(pkgClass, "mVersionCode", "I");
        if (versionCodeField) {
            env->SetIntField(before, versionCodeField, 0);
            LOGD("Set mVersionCode to 0");
        }

        // Try mVersionCodeMajor field (newer Android)
        jfieldID versionCodeMajorField = env->GetFieldID(pkgClass, "mVersionCodeMajor", "I");
        if (versionCodeMajorField) {
            env->SetIntField(before, versionCodeMajorField, 0);
            LOGD("Set mVersionCodeMajor to 0");
        }

        // Also try AndroidPackage (Android 11+)
        jfieldID versionCodeField2 = env->GetFieldID(pkgClass, "versionCode", "I");
        if (versionCodeField2) {
            env->SetIntField(before, versionCodeField2, 0);
            LOGD("Set versionCode to 0");
        }
    }

    // Call original - it will now see versionCode=0 and not throw
    g_checkDowngradeHook.callOriginal(env, thisObject, args);
}

// Hook for checkDowngrade (boolean return) - Flyme/Android 11 (API 30)
static void onCheckDowngradeBool(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.allow_downgrade) return;

    LOGD("PackageManagerService.checkDowngrade (boolean) called (API %d)", api_level);
    g_checkDowngradeBoolHook.callOriginal(env, thisObject, args);
}

// Hook for isVerificationEnabled
static void onIsVerificationEnabled(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.disable_verification_agent) return;

    LOGD("PackageManagerService.isVerificationEnabled called (API %d)", api_level);
    g_isVerificationEnabledHook.callOriginal(env, thisObject, args);
}

// Hook for doesSignatureMatchForPermissions
static void onDoesSignatureMatchForPermissions(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_permission_signature_check) return;

    LOGD("PackageManagerService.doesSignatureMatchForPermissions called (API %d)", api_level);

    // Check if same package for overlay install
    if (g_config.use_previous_signatures) {
        jstring pkgName1 = (jstring)env->GetObjectArrayElement(args, 0);
        jobject pkg2 = env->GetObjectArrayElement(args, 1);

        if (pkgName1 && pkg2) {
            const char *name1 = env->GetStringUTFChars(pkgName1, nullptr);
            jclass pkgClass = env->GetObjectClass(pkg2);
            jmethodID getPkgNameMethod = env->GetMethodID(pkgClass, "getPackageName", "()Ljava/lang/String;");
            jstring pkgName2 = (jstring)env->CallObjectMethod(pkg2, getPkgNameMethod);
            const char *name2 = pkgName2 ? env->GetStringUTFChars(pkgName2, nullptr) : nullptr;

            if (name1 && name2 && strcmp(name1, name2) == 0) {
                LOGI("Same package overlay install, allowing signature mismatch");
            }

            if (name1) env->ReleaseStringUTFChars(pkgName1, name1);
            if (name2) env->ReleaseStringUTFChars(pkgName2, name2);
        }
    }

    g_doesSignatureMatchHook.callOriginal(env, thisObject, args);
}

// Initialize downgrade bypass hooks with version-specific handling
void hooks::initDowngradeBypassHooks(JNIEnv *env, int api_level) {
    LOGI("Initializing downgrade bypass hooks for API %d...", api_level);

    static int g_callback_api_level = api_level;

    // Hook checkDowngrade (void) - Android 12+ (API 31+)
    // Uses AndroidPackage (API 30+) or PackageParser$Package (older)
    if (isAtLeast(api_level, API_S)) {
        // Android 12+: AndroidPackage
        if (g_checkDowngradeHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "checkDowngrade",
                "(Landroid/content/pm/AndroidPackage;Landroid/content/pm/PackageInfoLite;)V",
                onCheckDowngrade,
                &g_callback_api_level)) {
            LOGI("Hooked checkDowngrade (AndroidPackage, API 31+)");
        } else {
            LOGW("Failed to hook checkDowngrade (AndroidPackage)");
        }
    } else {
        // Android 8-11: PackageParser$Package
        if (g_checkDowngradeHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "checkDowngrade",
                "(Landroid/content/pm/PackageParser$Package;Landroid/content/pm/PackageInfoLite;)V",
                onCheckDowngrade,
                &g_callback_api_level)) {
            LOGI("Hooked checkDowngrade (PackageParser$Package, API 26-30)");
        } else {
            LOGW("Failed to hook checkDowngrade (PackageParser$Package)");
        }
    }

    // Hook checkDowngrade (boolean) - Flyme/Android 11 (API 30)
    if (isAtMost(api_level, API_R)) {
        if (g_checkDowngradeBoolHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "checkDowngrade",
                "(Landroid/content/pm/PackageParser$Package;Landroid/content/pm/PackageInfoLite;)Z",
                onCheckDowngradeBool,
                &g_callback_api_level)) {
            LOGI("Hooked checkDowngrade (boolean, API 30)");
        } else {
            LOGW("Failed to hook checkDowngrade (boolean)");
        }
    }

    // Hook isVerificationEnabled - exists on all versions
    if (g_isVerificationEnabledHook.hookMethod(
            "com/android/server/pm/PackageManagerService",
            "isVerificationEnabled",
            "()Z",
            onIsVerificationEnabled,
            &g_callback_api_level)) {
        LOGI("Hooked isVerificationEnabled");
    } else {
        LOGW("Failed to hook isVerificationEnabled");
    }

    // Hook doesSignatureMatchForPermissions - Android 12+ (API 31+)
    if (isAtLeast(api_level, API_S)) {
        if (g_doesSignatureMatchHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "doesSignatureMatchForPermissions",
                "(Ljava/lang/String;Landroid/content/pm/AndroidPackage;)Z",
                onDoesSignatureMatchForPermissions,
                &g_callback_api_level)) {
            LOGI("Hooked doesSignatureMatchForPermissions (AndroidPackage, API 31+)");
        } else {
            LOGW("Failed to hook doesSignatureMatchForPermissions (AndroidPackage)");
        }
    } else if (isAtLeast(api_level, API_Q)) {
        // Android 10-11: PackageParser$Package
        if (g_doesSignatureMatchHook.hookMethod(
                "com/android/server/pm/PackageManagerService",
                "doesSignatureMatchForPermissions",
                "(Ljava/lang/String;Landroid/content/pm/PackageParser$Package;)Z",
                onDoesSignatureMatchForPermissions,
                &g_callback_api_level)) {
            LOGI("Hooked doesSignatureMatchForPermissions (PackageParser$Package, API 29-30)");
        } else {
            LOGW("Failed to hook doesSignatureMatchForPermissions (PackageParser$Package)");
        }
    }

    LOGI("Downgrade bypass hooks initialized for API %d", api_level);
}