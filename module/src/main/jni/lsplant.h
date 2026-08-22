/*
 * LSPlant - ART Hooking Framework (Minimal for SVPatch)
 * Based on LSPosed/LSPlant
 */

#pragma once

#include <jni.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Hook handle
typedef void *LSPlantHook;

// Hook callback function type
typedef void (*LSPlantHookCallback)(JNIEnv *env, jobject thisObject, jobjectArray args, void *userData);

// Initialize LSPlant
bool LSPlantInit(JNIEnv *env, void *api);

// Hook a Java method
// clazz: class name (e.g., "android/util/apk/ApkSignatureVerifier")
// method_name: method name (e.g., "verifyV1Signature")
// method_sig: method signature (e.g., "(Ljava/lang/String;Z)Landroid/content/pm/PackageParser$SigningDetails;")
// callback: hook callback function
// userData: user data passed to callback
LSPlantHook LSPlantHookMethod(const char *clazz, const char *method_name, const char *method_sig,
                              LSPlantHookCallback callback, void *userData);

// Hook a static Java method
LSPlantHook LSPlantHookStaticMethod(const char *clazz, const char *method_name, const char *method_sig,
                                    LSPlantHookCallback callback, void *userData);

// Call original method
jobject LSPlantCallOriginal(LSPlantHook hook, JNIEnv *env, jobject thisObject, jobjectArray args);

// Call original static method
jobject LSPlantCallOriginalStatic(LSPlantHook hook, JNIEnv *env, jobjectArray args);

// Unhook
void LSPlantUnhook(LSPlantHook hook);

// Find class
jclass LSPlantFindClass(JNIEnv *env, const char *name);

// Get method ID
jmethodID LSPlantGetMethodID(JNIEnv *env, jclass clazz, const char *name, const char *sig);

// Get static method ID
jmethodID LSPlantGetStaticMethodID(JNIEnv *env, jclass clazz, const char *name, const char *sig);

// ART version detection
int LSPlantGetAndroidApiLevel(void);
const char *LSPlantGetArtVersion(void);

#ifdef __cplusplus
}
#endif

// C++ wrapper
#ifdef __cplusplus
namespace lsplant {

class Hook {
public:
    Hook() : handle_(nullptr) {}
    ~Hook() { if (handle_) LSPlantUnhook(handle_); }

    bool hookMethod(const char *clazz, const char *method_name, const char *method_sig,
                    LSPlantHookCallback callback, void *userData = nullptr) {
        handle_ = LSPlantHookMethod(clazz, method_name, method_sig, callback, userData);
        return handle_ != nullptr;
    }

    bool hookStaticMethod(const char *clazz, const char *method_name, const char *method_sig,
                          LSPlantHookCallback callback, void *userData = nullptr) {
        handle_ = LSPlantHookStaticMethod(clazz, method_name, method_sig, callback, userData);
        return handle_ != nullptr;
    }

    jobject callOriginal(JNIEnv *env, jobject thisObject, jobjectArray args) {
        return handle_ ? LSPlantCallOriginal(handle_, env, thisObject, args) : nullptr;
    }

    jobject callOriginalStatic(JNIEnv *env, jobjectArray args) {
        return handle_ ? LSPlantCallOriginalStatic(handle_, env, args) : nullptr;
    }

    void unhook() {
        if (handle_) {
            LSPlantUnhook(handle_);
            handle_ = nullptr;
        }
    }

    operator bool() const { return handle_ != nullptr; }

private:
    LSPlantHook handle_;
};

} // namespace lsplant
#endif