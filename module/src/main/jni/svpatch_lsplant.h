/*
 * LSPlant bridge — shared API between the hook engine and hook categories
 */
#pragma once

#include <jni.h>

namespace svlsplant {

// Identifiers used to route generated-stub dispatches to native handlers.
// Targets that may expose multiple overloads reserve consecutive slots
// (documented below); hooking enumerations allocate free slots from the
// documented base id onward.
enum HookId : int {
    // ApkSignatureVerifier.verifyV1Signature — slots 0..3
    SIG_VERIFY_V1 = 0,
    SIG_VERIFY_V1_END = 3,
    SIG_MIN_SCHEME_VERSION = 4,
    MSG_DIGEST_IS_EQUAL = 5,
    VERITY_PARSE_DIGEST = 6,
    VERITY_INTEGRITY = 7,
    MIN_SCHEME_ASSERT = 8,
    // StrictJarFile.<init> — slots 9..12
    JAR_STRICT_INIT = 9,
    JAR_STRICT_INIT_END = 12,
    JAR_VERIFY = 13,
    JAR_VERIFY_MESSAGE_DIGEST = 14,
    // SigningDetails.checkCapability/checkCapabilityRecover overloads — slots 15..20
    SD_CHECK_CAPABILITY = 15,
    SD_CHECK_CAPABILITY_RECOVER = 18,
    SD_MATCH_EXACTLY = 21,
    KEYSET_SHOULD_CHECK = 22,
    KEYSET_CHECK_UPGRADE = 23,
    // checkDowngrade void variants — slots 24..27
    DOWNGRADE_VOID = 24,
    DOWNGRADE_VOID_END = 27,
    DOWNGRADE_BOOL = 28,
    PMS_UTILS_VERIFY_SIGNATURES = 29,
    PMS_IS_VERIFICATION_ENABLED = 30,
    VP_IS_VERIFICATION_ENABLED = 31,
    VS_HANDLE_START_VERIFY = 32,
    VS_IS_ADB_VERIFICATION_ENABLED = 33,
    // doesSignatureMatchForPermissions overloads — slots 34..37
    DOES_SIG_MATCH_PERMS = 34,
    DOES_SIG_MATCH_PERMS_END = 37,
    CONTAINS_ALLOCATED_TABLE = 38,
    HOOK_ID_COUNT,
};

// True when no handler nor backup occupies the slot yet (used by enumeration
// helpers to allocate consecutive overload slots).
bool slotFree(HookId id);

// Replacement handler: return value is returned to the caller of the hooked
// method (boxed primitives are unboxed by the generated stub). Return nullptr
// only for void targets or to propagate a pending exception.
using HookHandler = jobject (*)(JNIEnv *env, jobjectArray args);

// One-time engine setup: ElfImg resolver, Dobby inline hooks, LSPlant Init,
// generation/loading of the callback provider class and RegisterNatives.
bool init(JNIEnv *env);

void registerHandler(HookId id, HookHandler handler);

// Install an LSPlant hook on clazz.name(sig). The handler must have been
// registered beforehand under the same id.
bool hookStatic(JNIEnv *env, HookId id, jclass clazz, const char *name, const char *sig);
bool hookInstance(JNIEnv *env, HookId id, jclass clazz, const char *name, const char *sig);

// Install a hook directly on a reflected java.lang.reflect.Method (used to
// hook every overload sharing a name, mirroring CorePatch behavior).
bool hookReflected(JNIEnv *env, HookId id, jobject reflected_method, bool isStatic);

// Invoke the backup (original) method with the original arguments from inside
// a running handler. Re-throws the cause of InvocationTargetException.
jobject callOriginal(JNIEnv *env, jobjectArray args);

// Boxing helpers for primitive returns
jobject boxBoolean(JNIEnv *env, jboolean v);
jobject boxInt(JNIEnv *env, jint v);
jobject boxLong(JNIEnv *env, jlong v);

} // namespace svlsplant
