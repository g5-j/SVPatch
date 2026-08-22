/*
 * Hooks header file
 */

#pragma once

#include <jni.h>

namespace hooks {

// Configuration (defined in SVPatch.cpp)
extern struct Config {
    bool bypass_signature_verification;
    bool allow_downgrade;
    bool bypass_digest_check;
    bool use_previous_signatures;
    bool disable_verification_agent;
    bool bypass_permission_signature_check;
} g_config;

// Initialize all hook categories with API level for version-specific handling
void initSignatureVerificationHooks(JNIEnv *env, int api_level);
void initDowngradeBypassHooks(JNIEnv *env, int api_level);
void initPackageManagerHooks(JNIEnv *env, int api_level);
void initApkVerifierHooks(JNIEnv *env, int api_level);

// Cleanup all hooks
void cleanup();

// Android version helpers
inline bool isAtLeast(int api_level, int target) { return api_level >= target; }
inline bool isAtMost(int api_level, int target) { return api_level <= target; }

// Android version constants
constexpr int API_O = 26;       // Android 8.0
constexpr int API_O_MR1 = 27;   // Android 8.1
constexpr int API_P = 28;       // Android 9
constexpr int API_Q = 29;       // Android 10
constexpr int API_R = 30;       // Android 11
constexpr int API_S = 31;       // Android 12
constexpr int API_S_V2 = 32;    // Android 12L
constexpr int API_TIRAMISU = 33; // Android 13
constexpr int API_UPSIDE_DOWN_CAKE = 34; // Android 14
constexpr int API_VANILLA_ICE_CREAM = 35; // Android 15
constexpr int API_BAKLAVA = 36; // Android 16

} // namespace hooks