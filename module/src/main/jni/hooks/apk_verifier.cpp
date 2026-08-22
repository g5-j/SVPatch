/*
 * APK Verifier Hooks
 * Hooks for StrictJarFile, PackageParser, and other APK verification internals
 * Supports Android 8-16+ (API 26-36)
 */

#include <jni.h>
#include <android/log.h>
#include <string>
#include <cstring>
#include "lsplant.h"
#include "hooks.h"

#define LOG_TAG "SVPatch-ApkVerify"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using namespace lsplant;
using namespace hooks;

// Global hooks
static Hook g_strictJarFileInitHook;
static Hook g_findEntryHook;
static Hook g_loadCertificatesHook;
static Hook g_convertToSignaturesHook;
static Hook g_packageParserParseApkHook;

// Hook for StrictJarFile constructor
static void onStrictJarFileInit(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_digest_check) return;

    LOGD("StrictJarFile constructor called (API %d)", api_level);
    g_strictJarFileInitHook.callOriginal(env, thisObject, args);
}

// Hook for findEntry - can be used to hide META-INF entries
static void onFindEntry(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_digest_check) return;

    jstring entryName = (jstring)env->GetObjectArrayElement(args, 0);
    if (entryName) {
        const char *name = env->GetStringUTFChars(entryName, nullptr);
        if (name && (strstr(name, "META-INF/") == name)) {
            LOGD("findEntry for META-INF: %s (API %d)", name, api_level);
        }
        env->ReleaseStringUTFChars(entryName, name);
    }

    g_findEntryHook.callOriginal(env, thisObject, args);
}

// Hook for loadCertificates - bypass certificate loading errors
static void onLoadCertificates(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_digest_check && !g_config.use_previous_signatures) return;

    LOGD("loadCertificates called (API %d)", api_level);
    g_loadCertificatesHook.callOriginal(env, thisObject, args);

    if (env->ExceptionCheck()) {
        LOGW("loadCertificates threw exception (API %d)", api_level);
        env->ExceptionClear();
    }
}

// Hook for convertToSignatures
static void onConvertToSignatures(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_digest_check) return;

    LOGD("convertToSignatures called (API %d)", api_level);
    g_convertToSignaturesHook.callOriginal(env, thisObject, args);
}

// Hook for PackageParser.parseApk
static void onParseApk(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData) {
    int api_level = *static_cast<int*>(userData);
    if (!g_config.bypass_signature_verification && !g_config.bypass_digest_check) return;

    LOGD("PackageParser.parseApk called (API %d)", api_level);
    g_packageParserParseApkHook.callOriginal(env, thisObject, args);
}

// Initialize APK verifier hooks with version-specific handling
void hooks::initApkVerifierHooks(JNIEnv *env, int api_level) {
    LOGI("Initializing APK verifier hooks for API %d...", api_level);

    static int g_callback_api_level = api_level;

    // Hook StrictJarFile constructor - all versions
    if (g_strictJarFileInitHook.hookMethod(
            "android/util/jar/StrictJarFile",
            "<init>",
            "(Ljava/lang/String;ZZ)V",
            onStrictJarFileInit,
            &g_callback_api_level)) {
        LOGI("Hooked StrictJarFile constructor");
    } else {
        LOGW("Failed to hook StrictJarFile constructor");
    }

    // Hook findEntry - all versions
    if (g_findEntryHook.hookMethod(
            "android/util/jar/StrictJarFile",
            "findEntry",
            "(Ljava/lang/String;)Ljava/util/zip/ZipEntry;",
            onFindEntry,
            &g_callback_api_level)) {
        LOGI("Hooked StrictJarFile.findEntry");
    } else {
        LOGW("Failed to hook StrictJarFile.findEntry");
    }

    // Hook loadCertificates in ApkSignatureVerifier - version dependent
    if (isAtLeast(api_level, API_TIRAMISU)) {
        // Android 13+: ParseResult API (3 args)
        if (g_loadCertificatesHook.hookStaticMethod(
                "android/util/apk/ApkSignatureVerifier",
                "loadCertificates",
                "(Landroid/content/pm/parsing/result/ParseInput;Landroid/util/jar/StrictJarFile;Ljava/util/zip/ZipEntry;)Landroid/content/pm/parsing/result/ParseResult;",
                onLoadCertificates,
                &g_callback_api_level)) {
            LOGI("Hooked ApkSignatureVerifier.loadCertificates (ParseResult, API 33+)");
        } else {
            LOGW("Failed to hook ApkSignatureVerifier.loadCertificates (ParseResult)");
        }
    } else {
        // Android 8-12: 2 args
        if (g_loadCertificatesHook.hookStaticMethod(
                "android/util/apk/ApkSignatureVerifier",
                "loadCertificates",
                "(Landroid/util/jar/StrictJarFile;Ljava/util/zip/ZipEntry;)[[Ljava/security/cert/Certificate;",
                onLoadCertificates,
                &g_callback_api_level)) {
            LOGI("Hooked ApkSignatureVerifier.loadCertificates (2 args, API 26-32)");
        } else {
            LOGW("Failed to hook ApkSignatureVerifier.loadCertificates (2 args)");
        }
    }

    // Hook convertToSignatures - all versions
    if (g_convertToSignaturesHook.hookStaticMethod(
            "android/util/apk/ApkSignatureVerifier",
            "convertToSignatures",
            "([[Ljava/security/cert/Certificate;)[Landroid/content/pm/Signature;",
            onConvertToSignatures,
            &g_callback_api_level)) {
        LOGI("Hooked ApkSignatureVerifier.convertToSignatures");
    } else {
        LOGW("Failed to hook ApkSignatureVerifier.convertToSignatures");
    }

    // Hook PackageParser.parseApk - version dependent
    if (isAtLeast(api_level, API_S)) {
        // Android 12+: different signature
        if (g_packageParserParseApkHook.hookStaticMethod(
                "android/content/pm/PackageParser",
                "parseApk",
                "(Ljava/io/File;Landroid/content/pm/PackageParser$ParseFlags;I)Landroid/content/pm/PackageParser$Package;",
                onParseApk,
                &g_callback_api_level)) {
            LOGI("Hooked PackageParser.parseApk (API 31+)");
        }
    } else if (isAtLeast(api_level, API_Q)) {
        // Android 10-11
        if (g_packageParserParseApkHook.hookStaticMethod(
                "android/content/pm/PackageParser",
                "parseApk",
                "(Ljava/io/File;Landroid/content/pm/PackageParser$ParseFlags;I)Landroid/content/pm/PackageParser$Package;",
                onParseApk,
                &g_callback_api_level)) {
            LOGI("Hooked PackageParser.parseApk (API 29-30)");
        }
    } else {
        // Android 8-9
        if (g_packageParserParseApkHook.hookStaticMethod(
                "android/content/pm/PackageParser",
                "parseApk",
                "(Ljava/io/File;Landroid/content/pm/PackageParser$ParseFlags;I)Landroid/content/pm/PackageParser$Package;",
                onParseApk,
                &g_callback_api_level)) {
            LOGI("Hooked PackageParser.parseApk (API 26-28)");
        }
    }

    LOGI("APK verifier hooks initialized for API %d", api_level);
}