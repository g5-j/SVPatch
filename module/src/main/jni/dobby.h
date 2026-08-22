/*
 * Dobby - A lightweight hooking library for Android
 * Minimal header for SVPatch
 */

#pragma once

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DOBBY_HOOK_SUCCESS = 0,
    DOBBY_HOOK_ERROR = -1,
    DOBBY_HOOK_ERROR_INVALID_ADDRESS = -2,
    DOBBY_HOOK_ERROR_ALREADY_HOOKED = -3,
    DOBBY_HOOK_ERROR_NOT_HOOKED = -4,
    DOBBY_HOOK_ERROR_UNSUPPORTED = -5,
} DobbyHookResult;

typedef enum {
    DOBBY_SYMBOL_RESOLVER_SUCCESS = 0,
    DOBBY_SYMBOL_RESOLVER_ERROR = -1,
    DOBBY_SYMBOL_RESOLVER_ERROR_NOT_FOUND = -2,
} DobbySymbolResolverResult;

// Initialize Dobby
int DobbyInitialize(void);

// Hook a function
// address: target function address
// replace: replacement function
// origin: pointer to store original function address
DobbyHookResult DobbyHook(void *address, void *replace, void **origin);

// Unhook a function
DobbyHookResult DobbyUnHook(void *address);

// Destroy a hook
DobbyHookResult DobbyDestroy(void *address);

// Resolve symbol in a shared library
// library_name: NULL for current process, or library name like "libc.so"
// symbol_name: symbol to resolve
void *DobbySymbolResolver(const char *library_name, const char *symbol_name);

// Get the address of a symbol in the current process
void *DobbySymbolResolverByName(const char *symbol_name);

#ifdef __cplusplus
}
#endif