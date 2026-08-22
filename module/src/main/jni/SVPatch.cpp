/*
 * SVPatch - Zygisk module to disable signature verification and allow app downgrades
 * Pure native implementation using LSPlant + Dobby (no Xposed/LSPosed required)
 * Supports Android 8-16+ (API 26-36)
 *
 * All Java-level hooks are installed in system_server: APK signature
 * verification, downgrade checks and the verification agent run there for
 * every install path (adb, session-based installers, Play Store).
 */

#include <jni.h>
#include <android/log.h>

#include <fstream>
#include <mutex>
#include <sstream>
#include <string>

#include "svpatch_lsplant.h"
#include "hooks/hooks.h"
#include "zygisk.hpp"

#define LOG_TAG "SVPatch"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using zygisk::Api;
using zygisk::AppSpecializeArgs;
using zygisk::ServerSpecializeArgs;

namespace hooks {
// Configuration defaults — enabled unless config.json explicitly disables.
Config g_config{
    .bypass_signature_verification = true,
    .allow_downgrade = true,
    .bypass_digest_check = true,
    .use_previous_signatures = true,
    .disable_verification_agent = true,
    .bypass_permission_signature_check = true,
};
} // namespace hooks

using namespace hooks;

static Api *g_api = nullptr;
static std::mutex g_hooks_mutex;
static int g_api_level = 0;

// Get Android API level
static int getApiLevel(JNIEnv *env) {
    if (g_api_level > 0) return g_api_level;

    jclass version_class = env->FindClass("android/os/Build$VERSION");
    if (!version_class) return 0;

    jfieldID sdk_int = env->GetStaticFieldID(version_class, "SDK_INT", "I");
    if (!sdk_int) return 0;

    g_api_level = env->GetStaticIntField(version_class, sdk_int);
    env->DeleteLocalRef(version_class);

    LOGI("Android API Level: %d", g_api_level);
    return g_api_level;
}

// Parse configuration from the module directory (Zygisk-provided fd)
static void parseConfig() {
    if (!g_api) return;

    int fd = g_api->getModuleDir();
    if (fd < 0) return;

    char path[512];
    snprintf(path, sizeof(path), "/proc/self/fd/%d/config.json", fd);

    std::ifstream f(path);
    if (!f) return;

    std::stringstream ss;
    ss << f.rdbuf();
    std::string json = ss.str();
    if (json.size() > 8192) return;

    // Remove whitespace to handle both "key":true and "key": true
    std::string compact;
    compact.reserve(json.size());
    for (char c : json) {
        if (!std::isspace(static_cast<unsigned char>(c))) compact.push_back(c);
    }

    auto get_bool = [&compact](const char *key) -> int {
        std::string key_prefix = std::string("\"") + key + "\":";
        size_t pos = compact.find(key_prefix);
        if (pos == std::string::npos) return -1; // key not found
        pos += key_prefix.size();
        if (pos + 4 <= compact.size() && compact.compare(pos, 4, "true") == 0) return 1;
        if (pos + 5 <= compact.size() && compact.compare(pos, 5, "false") == 0) return 0;
        return -1;
    };

    int v;
    if ((v = get_bool("bypass_signature_verification")) != -1) g_config.bypass_signature_verification = v;
    if ((v = get_bool("allow_downgrade")) != -1) g_config.allow_downgrade = v;
    if ((v = get_bool("bypass_digest_check")) != -1) g_config.bypass_digest_check = v;
    if ((v = get_bool("use_previous_signatures")) != -1) g_config.use_previous_signatures = v;
    if ((v = get_bool("disable_verification_agent")) != -1) g_config.disable_verification_agent = v;
    if ((v = get_bool("bypass_permission_signature_check")) != -1) g_config.bypass_permission_signature_check = v;

    LOGI("Config loaded from %s", path);
}

// Install all hooks in system_server
static void installSystemServerHooks(JNIEnv *env) {
    std::lock_guard<std::mutex> lock(g_hooks_mutex);

    if (!svlsplant::init(env)) {
        LOGE("Failed to initialize hook engine (LSPlant/Dobby)");
        return;
    }

    int api_level = getApiLevel(env);
    parseConfig();
    LOGI(
        "Installing system_server hooks for API %d "
        "(sig=%d digest=%d downgrade=%d agent=%d permsig=%d)...",
        api_level, g_config.bypass_signature_verification,
        g_config.bypass_digest_check, g_config.allow_downgrade,
        g_config.disable_verification_agent,
        g_config.bypass_permission_signature_check);

    // Signature verification bypass (ApkSignatureVerifier & friends).
    // Covers the adb-install path; harmless when idle.
    if (g_config.bypass_signature_verification || g_config.bypass_digest_check ||
        g_config.use_previous_signatures) {
        hooks::initSignatureVerificationHooks(env, api_level);
    }

    // JAR digest / capability / key-set checks
    if (g_config.bypass_signature_verification || g_config.bypass_digest_check) {
        hooks::initApkVerifierHooks(env, api_level);
    }

    // Downgrade checks (PMS <= 12L, PackageManagerServiceUtils >= 13)
    if (g_config.allow_downgrade) {
        hooks::initDowngradeBypassHooks(env, api_level);
    }

    // Verification agent + permission signature checks
    if (g_config.disable_verification_agent ||
        g_config.bypass_permission_signature_check ||
        g_config.bypass_signature_verification) {
        hooks::initPackageManagerHooks(env, api_level);
    }

    LOGI("system_server hooks installed successfully");
}

class SVPatchModule : public zygisk::ModuleBase {
public:
    void onLoad(Api *api, JNIEnv *env) override {
        // Store handles only; defer engine init until we actually hook a
        // process (best practice: minimal work per fork).
        this->api = api;
        this->env = env;
        g_api = api;
        LOGD("SVPatch loaded");
    }

    void preAppSpecialize(AppSpecializeArgs *args) override {
        // App processes need no hooks: all APK verification happens inside
        // system_server. Do NOT request DLCLOSE_MODULE_LIBRARY either — the
        // system_server LSPlant hooks point into this library.
#if !defined(NDEBUG)
        jstring nice_name = args->nice_name;
        const char *name = nice_name ? env->GetStringUTFChars(nice_name, nullptr) : nullptr;
        LOGD("preAppSpecialize: %s", name ? name : "(null)");
        if (name) env->ReleaseStringUTFChars(nice_name, name);
#endif
    }

    void postAppSpecialize(const AppSpecializeArgs *args) override {}

    void preServerSpecialize(ServerSpecializeArgs *args) override {
        LOGD("preServerSpecialize: system_server");
        installSystemServerHooks(env);
    }

    void postServerSpecialize(const ServerSpecializeArgs *args) override {}

private:
    Api *api;
    JNIEnv *env;
};

REGISTER_ZYGISK_MODULE(SVPatchModule)
