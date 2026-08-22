/*
 * SVPatch - Zygisk module to disable signature verification and allow app downgrades
 * Pure native implementation, no Xposed/LSPosed required
 * Supports Android 8-16+ (API 26-36)
 */

#include <jni.h>
#include <android/log.h>
#include <android/api-level.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <mutex>
#include <fstream>
#include <sstream>

#include "zygisk.hpp"
#include "dobby.h"
#include "lsplant.h"

#define LOG_TAG "SVPatch"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using zygisk::Api;
using zygisk::AppSpecializeArgs;
using zygisk::ServerSpecializeArgs;
using namespace hooks;

// Forward declarations
namespace hooks {
    void initSignatureVerificationHooks(JNIEnv *env, int api_level);
    void initDowngradeBypassHooks(JNIEnv *env, int api_level);
    void initPackageManagerHooks(JNIEnv *env, int api_level);
    void initApkVerifierHooks(JNIEnv *env, int api_level);
    void cleanup();
}

// Global state
static Api *g_api = nullptr;
static JNIEnv *g_env = nullptr;
static std::mutex g_hooks_mutex;
static bool g_app_hooks_installed = false;
static bool g_system_hooks_installed = false;
static int g_api_level = 0;

// Configuration (declared in namespace hooks via hooks.h)
namespace hooks {
struct Config {
    bool bypass_signature_verification = true;
    bool allow_downgrade = true;
    bool bypass_digest_check = true;
    bool use_previous_signatures = true;
    bool disable_verification_agent = true;
    bool bypass_permission_signature_check = true;
} g_config;
}

// Helper: Check if we should hook this process
static bool shouldHookApp(const char *nice_name) {
    if (!nice_name) return false;
    std::string name(nice_name);
    // Hook package installer, package manager, and system apps
    return name.find("com.android.packageinstaller") != std::string::npos ||
           name.find("com.google.android.packageinstaller") != std::string::npos ||
           name.find("com.android.vending") != std::string::npos ||
           name.find("com.android.defcontainer") != std::string::npos ||
           name.find("android") == 0;  // Hook system processes
}

// Get Android API level
static int getApiLevel(JNIEnv *env) {
    if (g_api_level > 0) return g_api_level;

    jclass versionClass = env->FindClass("android/os/Build$VERSION");
    if (!versionClass) return 0;

    jfieldID sdkIntField = env->GetStaticFieldID(versionClass, "SDK_INT", "I");
    if (!sdkIntField) return 0;

    g_api_level = env->GetStaticIntField(versionClass, sdkIntField);
    env->DeleteLocalRef(versionClass);

    LOGI("Android API Level: %d", g_api_level);
    return g_api_level;
}

// Parse configuration from module directory
static void parseConfig() {
    if (!g_api) return;

    int fd = g_api->getModuleDir();
    if (fd < 0) return;

    char path[512];
    snprintf(path, sizeof(path), "/proc/self/fd/%d/config.json", fd);

    FILE *f = fopen(path, "r");
    if (!f) return;

    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (len > 0 && len < 8192) {
        char *buf = new char[len + 1];
        fread(buf, 1, len, f);
        buf[len] = '\0';
        fclose(f);

        std::string json(buf);
        delete[] buf;

        if (json.find("\"bypass_signature_verification\":false") != std::string::npos)
            g_config.bypass_signature_verification = false;
        if (json.find("\"allow_downgrade\":false") != std::string::npos)
            g_config.allow_downgrade = false;
        if (json.find("\"bypass_digest_check\":false") != std::string::npos)
            g_config.bypass_digest_check = false;
        if (json.find("\"use_previous_signatures\":false") != std::string::npos)
            g_config.use_previous_signatures = false;
        if (json.find("\"disable_verification_agent\":false") != std::string::npos)
            g_config.disable_verification_agent = false;
        if (json.find("\"bypass_permission_signature_check\":false") != std::string::npos)
            g_config.bypass_permission_signature_check = false;

        LOGI("Config loaded from %s", path);
    } else {
        fclose(f);
    }
}

// Install all hooks for app processes
static void installAppHooks(JNIEnv *env) {
    std::lock_guard<std::mutex> lock(g_hooks_mutex);
    if (g_app_hooks_installed) return;

    int api_level = getApiLevel(env);
    LOGI("Installing app hooks for API %d...", api_level);

    if (g_config.bypass_signature_verification) {
        hooks::initSignatureVerificationHooks(env, api_level);
    }
    if (g_config.bypass_digest_check || g_config.use_previous_signatures) {
        hooks::initApkVerifierHooks(env, api_level);
    }

    g_app_hooks_installed = true;
    LOGI("App hooks installed successfully");
}

// Install all hooks for system_server
static void installSystemServerHooks(JNIEnv *env) {
    std::lock_guard<std::mutex> lock(g_hooks_mutex);
    if (g_system_hooks_installed) return;

    int api_level = getApiLevel(env);
    LOGI("Installing system_server hooks for API %d...", api_level);

    if (g_config.allow_downgrade) {
        hooks::initDowngradeBypassHooks(env, api_level);
    }
    if (g_config.disable_verification_agent) {
        hooks::initPackageManagerHooks(env, api_level);
    }
    if (g_config.bypass_permission_signature_check) {
        hooks::initPackageManagerHooks(env, api_level);
    }

    g_system_hooks_installed = true;
    LOGI("System_server hooks installed successfully");
}

class SVPatchModule : public zygisk::ModuleBase {
public:
    void onLoad(Api *api, JNIEnv *env) override {
        this->api = api;
        this->env = env;
        g_api = api;
        g_env = env;

        LOGI("SVPatch loaded");

        // Initialize Dobby
        if (DobbyInitialize() != 0) {
            LOGE("Failed to initialize Dobby");
        } else {
            LOGI("Dobby initialized");
        }

        // Initialize LSPlant for ART hooking
        if (!LSPlantInit(env, api)) {
            LOGE("Failed to initialize LSPlant");
        } else {
            LOGI("LSPlant initialized");
        }

        // Get API level early
        getApiLevel(env);

        // Parse configuration
        parseConfig();

        LOGI("Config: sig_verify=%d, downgrade=%d, digest=%d, prev_sig=%d, verify_agent=%d, perm_sig=%d",
             g_config.bypass_signature_verification, g_config.allow_downgrade,
             g_config.bypass_digest_check, g_config.use_previous_signatures,
             g_config.disable_verification_agent, g_config.bypass_permission_signature_check);
    }

    void preAppSpecialize(AppSpecializeArgs *args) override {
        // Get process name
        jstring nice_name = args->nice_name;
        const char *name = env->GetStringUTFChars(nice_name, nullptr);

        LOGI("preAppSpecialize: %s (uid=%d, api=%d)", name, args->uid, g_api_level);

        // Hook target processes
        if (shouldHookApp(name)) {
            // Enable dlclose after specialization to reduce memory footprint
            api->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
            installAppHooks(env);
        }

        env->ReleaseStringUTFChars(nice_name, name);
    }

    void postAppSpecialize(const AppSpecializeArgs *args) override {
        // Additional hooks after specialization if needed
    }

    void preServerSpecialize(ServerSpecializeArgs *args) override {
        LOGI("preServerSpecialize: system_server (api=%d)", g_api_level);
        installSystemServerHooks(env);
    }

    void postServerSpecialize(const ServerSpecializeArgs *args) override {
        // Additional hooks after system_server specialization
    }

private:
    Api *api;
    JNIEnv *env;
};

REGISTER_ZYGISK_MODULE(SVPatchModule)