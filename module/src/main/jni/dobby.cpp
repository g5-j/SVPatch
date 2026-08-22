/*
 * Dobby Stub Implementation for SVPatch
 * Minimal stubs - real hooking is done via LSPlant for Java methods.
 * DobbyInitialize is required by SVPatch.cpp but native hooks are not used.
 */

#include "dobby.h"
#include <android/log.h>

#define LOG_TAG "Dobby"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

int DobbyInitialize(void) {
    LOGI("Dobby stub initialized (native hooks not used)");
    return 0;
}

DobbyHookResult DobbyHook(void *address, void *replace, void **origin) {
    (void)address; (void)replace; (void)origin;
    return DOBBY_HOOK_ERROR_UNSUPPORTED;
}

DobbyHookResult DobbyUnHook(void *address) {
    (void)address;
    return DOBBY_HOOK_ERROR_UNSUPPORTED;
}

DobbyHookResult DobbyDestroy(void *address) {
    (void)address;
    return DOBBY_HOOK_ERROR_UNSUPPORTED;
}

void *DobbySymbolResolver(const char *library_name, const char *symbol_name) {
    (void)library_name; (void)symbol_name;
    return nullptr;
}

void *DobbySymbolResolverByName(const char *symbol_name) {
    (void)symbol_name;
    return nullptr;
}
