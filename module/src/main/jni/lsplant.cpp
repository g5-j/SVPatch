/*
 * LSPlant Implementation - Minimal ART Hooking for SVPatch
 * Based on LSPosed/LSPlant
 */

#include <jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <string>
#include <vector>
#include <mutex>
#include <unordered_map>

#define LOG_TAG "LSPlant"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

// ArtMethod structure (simplified, version-dependent)
struct ArtMethod {
    uint32_t declaring_class_;
    uint32_t access_flags_;
    uint32_t dex_code_item_offset_;
    uint32_t dex_method_index_;
    uint32_t method_index_;
    
    union {
        struct {
            void* entry_point_from_quick_code_;
            void* entry_point_from_interpreter_;
        } ptr_sized_fields_;
        void* data_[2];
    };
};

// Hook entry
struct HookEntry {
    ArtMethod* method;
    void* original_entry;
    void* trampoline;
    void (*callback)(JNIEnv*, jobject, jobjectArray, void*);
    void* user_data;
    bool is_static;
};

static std::mutex g_hooks_mutex;
static std::unordered_map<void*, HookEntry> g_hooks;
static JavaVM* g_jvm = nullptr;
static JNIEnv* g_main_env = nullptr;
static void* g_libart = nullptr;
static int g_api_level = 0;

// Forward declarations
extern "C" void art_quick_trampoline();
extern "C" void art_quick_to_interpreter_bridge();

static bool init_libart(JNIEnv* env) {
    if (g_libart) return true;

    g_libart = dlopen("libart.so", RTLD_NOW);
    if (!g_libart) {
        LOGE("Failed to dlopen libart.so");
        return false;
    }

    LOGI("libart.so loaded");
    return true;
}

static ArtMethod* jmethodID_to_ArtMethod(jmethodID method_id) {
    // On most ART versions, jmethodID is a pointer to ArtMethod
    return reinterpret_cast<ArtMethod*>(method_id);
}

static jmethodID find_method(JNIEnv* env, const char* class_name, const char* method_name, const char* sig, bool is_static) {
    jclass clazz = env->FindClass(class_name);
    if (!clazz) {
        LOGE("Class not found: %s", class_name);
        return nullptr;
    }

    jmethodID method = is_static
        ? env->GetStaticMethodID(clazz, method_name, sig)
        : env->GetMethodID(clazz, method_name, sig);

    if (!method) {
        LOGE("Method not found: %s.%s%s", class_name, method_name, sig);
    }

    env->DeleteLocalRef(clazz);
    return method;
}

static void hook_callback_trampoline(JNIEnv* env, jobject this_obj, jobjectArray args, void* user_data) {
    HookEntry* entry = reinterpret_cast<HookEntry*>(user_data);
    if (entry && entry->callback) {
        entry->callback(env, this_obj, args, entry->user_data);
    }
}

static void* create_trampoline(HookEntry* entry) {
    // For simplicity, we'll use a generic trampoline
    // In production, this would be architecture-specific assembly
    return reinterpret_cast<void*>(&hook_callback_trampoline);
}

static bool install_hook(ArtMethod* method, void* new_entry, void** old_entry) {
    if (!method) return false;

    // Save original entry point
    *old_entry = method->ptr_sized_fields_.entry_point_from_quick_code_;

    // Replace entry point
    method->ptr_sized_fields_.entry_point_from_quick_code_ = new_entry;

    LOGI("Hook installed: method=%p, old=%p, new=%p", method, *old_entry, new_entry);
    return true;
}

static bool uninstall_hook(ArtMethod* method, void* old_entry) {
    if (!method) return false;

    method->ptr_sized_fields_.entry_point_from_quick_code_ = old_entry;
    LOGI("Hook removed: method=%p", method);
    return true;
}

// Public API

extern "C" bool LSPlantInit(JNIEnv* env, void* api) {
    g_main_env = env;
    env->GetJavaVM(&g_jvm);

    g_api_level = env->GetVersion(); // Approximate

    if (!init_libart(env)) {
        return false;
    }

    LOGI("LSPlant initialized (API level: %d)", g_api_level);
    return true;
}

extern "C" void* LSPlantHookMethod(const char* clazz, const char* method_name, const char* method_sig,
                                   void (*callback)(JNIEnv*, jobject, jobjectArray, void*), void* user_data) {
    JNIEnv* env = g_main_env;
    if (!env) return nullptr;

    jmethodID method_id = find_method(env, clazz, method_name, method_sig, false);
    if (!method_id) return nullptr;

    ArtMethod* method = jmethodID_to_ArtMethod(method_id);
    if (!method) return nullptr;

    HookEntry entry;
    entry.method = method;
    entry.callback = callback;
    entry.user_data = user_data;
    entry.is_static = false;

    void* trampoline = create_trampoline(&entry);
    entry.trampoline = trampoline;

    void* old_entry = nullptr;
    if (!install_hook(method, trampoline, &old_entry)) {
        return nullptr;
    }

    entry.original_entry = old_entry;

    std::lock_guard<std::mutex> lock(g_hooks_mutex);
    g_hooks[reinterpret_cast<void*>(method)] = entry;

    LOGI("Hooked method: %s.%s%s", clazz, method_name, method_sig);
    return reinterpret_cast<void*>(method);
}

extern "C" void* LSPlantHookStaticMethod(const char* clazz, const char* method_name, const char* method_sig,
                                         void (*callback)(JNIEnv*, jobject, jobjectArray, void*), void* user_data) {
    JNIEnv* env = g_main_env;
    if (!env) return nullptr;

    jmethodID method_id = find_method(env, clazz, method_name, method_sig, true);
    if (!method_id) return nullptr;

    ArtMethod* method = jmethodID_to_ArtMethod(method_id);
    if (!method) return nullptr;

    HookEntry entry;
    entry.method = method;
    entry.callback = callback;
    entry.user_data = user_data;
    entry.is_static = true;

    void* trampoline = create_trampoline(&entry);
    entry.trampoline = trampoline;

    void* old_entry = nullptr;
    if (!install_hook(method, trampoline, &old_entry)) {
        return nullptr;
    }

    entry.original_entry = old_entry;

    std::lock_guard<std::mutex> lock(g_hooks_mutex);
    g_hooks[reinterpret_cast<void*>(method)] = entry;

    LOGI("Hooked static method: %s.%s%s", clazz, method_name, method_sig);
    return reinterpret_cast<void*>(method);
}

extern "C" jobject LSPlantCallOriginal(void* hook, JNIEnv* env, jobject this_obj, jobjectArray args) {
    std::lock_guard<std::mutex> lock(g_hooks_mutex);
    auto it = g_hooks.find(hook);
    if (it == g_hooks.end()) return nullptr;

    HookEntry& entry = it->second;
    if (!entry.original_entry) return nullptr;

    // Temporarily restore original entry
    void* current = entry.method->ptr_sized_fields_.entry_point_from_quick_code_;
    entry.method->ptr_sized_fields_.entry_point_from_quick_code_ = entry.original_entry;

    // Call original method via JNI
    jmethodID method_id = reinterpret_cast<jmethodID>(entry.method);
    jobject result = env->CallObjectMethodA(this_obj, method_id, nullptr); // Simplified

    // Restore hook
    entry.method->ptr_sized_fields_.entry_point_from_quick_code_ = current;

    return result;
}

extern "C" jobject LSPlantCallOriginalStatic(void* hook, JNIEnv* env, jobjectArray args) {
    std::lock_guard<std::mutex> lock(g_hooks_mutex);
    auto it = g_hooks.find(hook);
    if (it == g_hooks.end()) return nullptr;

    HookEntry& entry = it->second;
    if (!entry.original_entry) return nullptr;

    void* current = entry.method->ptr_sized_fields_.entry_point_from_quick_code_;
    entry.method->ptr_sized_fields_.entry_point_from_quick_code_ = entry.original_entry;

    jmethodID method_id = reinterpret_cast<jmethodID>(entry.method);
    jobject result = env->CallStaticObjectMethodA(reinterpret_cast<jclass>(entry.method), method_id, nullptr);

    entry.method->ptr_sized_fields_.entry_point_from_quick_code_ = current;

    return result;
}

extern "C" void LSPlantUnhook(void* hook) {
    std::lock_guard<std::mutex> lock(g_hooks_mutex);
    auto it = g_hooks.find(hook);
    if (it == g_hooks.end()) return;

    HookEntry& entry = it->second;
    uninstall_hook(entry.method, entry.original_entry);
    g_hooks.erase(it);
    LOGI("Unhooked method");
}

extern "C" jclass LSPlantFindClass(JNIEnv* env, const char* name) {
    return env->FindClass(name);
}

extern "C" jmethodID LSPlantGetMethodID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
    return env->GetMethodID(clazz, name, sig);
}

extern "C" jmethodID LSPlantGetStaticMethodID(JNIEnv* env, jclass clazz, const char* name, const char* sig) {
    return env->GetStaticMethodID(clazz, name, sig);
}

extern "C" int LSPlantGetAndroidApiLevel() {
    return g_api_level;
}

extern "C" const char* LSPlantGetArtVersion() {
    return "unknown";
}