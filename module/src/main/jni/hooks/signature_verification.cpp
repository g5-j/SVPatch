/*
 * Signature Verification Hooks — native port of CorePatch's
 * ApkSignatureVerifierHook (GPL-2.0, LSPosed/CorePatch).
 *
 * All hooks run in system_server, where APK signature verification for
 * installs actually happens (VerifyingSession -> ApkSignatureVerifier).
 * Supports Android 8-16+ (API 26-36).
 */

#include <jni.h>
#include <android/log.h>

#include <string>
#include <vector>

#include "hook_utils.h"
#include "hooks.h"

#define LOG_TAG "SVPatch-SigVerify"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

using namespace hooks;
using namespace svlsplant;

namespace {

// PackageManager.INSTALL_PARSE_FAILED_NO_CERTIFICATES
constexpr jint kNoCertificates = -103;
constexpr jint kSchemeJarV1 = 1;

// Fallback certificate bytes (CorePatch Constant.SIGNATURE) used when the APK
// carries no parsable v1 signature at all.
constexpr const char kDummySignatureHex[] =
    "308203c6308202aea003020102021426d148b7c65944abcf3a683b4c3dd3b139c4ec85"
    "300d06092a864886f70d01010b05003074310b30090603550406130255533113301106"
    "03550408130a43616c69666f726e6961311630140603550407130d4d6f756e7461696e"
    "205669657731143012060355040a130b476f6f676c6520496e632e3110300e06035504"
    "0b1307416e64726f69643110300e06035504031307416e64726f6964301e170d313930"
    "3130323138353233385a170d3439303130323138353233385a3074310b300906035504"
    "0613025553311330110603550408130a43616c69666f726e6961311630140603550407"
    "130d4d6f756e7461696e205669657731163014060355040a130b476f6f676c6520496e"
    "632e3110300e060355040b1307416e64726f69643110300e06035504031307416e6472"
    "6f696430820122300d06092a864886f70d01010105000382010f003082010a02820101"
    "0087fcde48d9beaeba37b733a397ae586fb42b6c3f4ce758dc3ef1327754a049b58f73"
    "8664ece587994f1c6362f98c9be5fe82c72177260c390781f74a10a8a6f05a6b5ca0c7"
    "c5826e15526d8d7f0e74f2170064896b0cf32634a388e1a975ed6bab10744d9b371cba"
    "85069834bf098f1de0205cdee8e715759d302a64d248067a15b9beea11b61305e367ac"
    "71b1a898bf2eec7342109c9c5813a579d8a1b3e6a3fe290ea82e27fdba748a663f73cc"
    "a5807cff1e4ad6f3ccca7c02945926a47279d1159599d4ecf01c9d0b62e385c6320a7a"
    "1e4ddc9833f237e814b34024b9ad108a5b00786ea15593a50ca7987cbbdc203c096eed"
    "5ff4bf8a63d27d33ecc963990203010001a350304e300c0603551d13040530030101ff"
    "301d0603551d0e04160414a361efb002034d596c3a60ad7b0332012a16aee3301f0603"
    "551d23041830168014a361efb002034d596c3a60ad7b0332012a16aee3300d06092a86"
    "4886f70d01010b0500038201010022ccb684a7a8706f3ee7c81d6750fd662bf39f8480"
    "5862040b625ddf378eeefae5a4f1f283deea61a3c7f8e7963fd745415153a531912b82"
    "b596e7409287ba26fb80cedba18f22ae3d987466e1fdd88e440402b2ea2819db5392ca"
    "dee501350e81b8791675ea1a2ed7ef7696dff273f13fb742bb9625fa12ce9c2cb0b7b3"
    "d94b21792f1252b1d9e4f7012cb341b62ff556e6864b40927e942065d8f0f51273fcda"
    "979b8832dd5562c79acf719de6be5aee2a85f89265b071bf38339e2d31041bc501d5e0"
    "c034ab1cd9c64353b10ee70b49274093d13f733eb9d3543140814c72f8e003f301c7a0"
    "0b1872cc008ad55e26df2e8f07441002c4bcb7dc746745f0db";

// Cached reflection handles resolved once at install time
jclass g_sig_cls = nullptr;        // android.content.pm.Signature
jmethodID g_sig_ctor = nullptr;    // Signature(byte[])
jobject g_dummy_sigs = nullptr;    // global Signature[] { dummy }
jobject g_sd_ctor = nullptr;       // SigningDetails(Signature[], int)
jobject g_sdw_ctor = nullptr;      // SigningDetailsWithDigests(SigningDetails, Map)
jobject g_jar_ctor = nullptr;      // StrictJarFile(String, boolean, boolean)
jobject g_find_entry_m = nullptr;  // StrictJarFile.findEntry(String)
jobject g_load_certs_m = nullptr;  // ApkSignatureVerifier.loadCertificates(...)
jobject g_convert_m = nullptr;     // ApkSignatureVerifier.convertToSignatures
bool g_load_certs_pr = false;      // loadCertificates returns ParseResult (API 33+)

int HexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 0;
}

jbyteArray HexBytes(JNIEnv *env) {
    std::vector<jbyte> buf;
    buf.reserve(sizeof(kDummySignatureHex) / 2);
    for (size_t i = 0; kDummySignatureHex[i] && kDummySignatureHex[i + 1]; i += 2) {
        buf.push_back(static_cast<jbyte>((HexVal(kDummySignatureHex[i]) << 4) |
                                         HexVal(kDummySignatureHex[i + 1])));
    }
    jbyteArray arr = env->NewByteArray(static_cast<jsize>(buf.size()));
    if (arr) env->SetByteArrayRegion(arr, 0, static_cast<jsize>(buf.size()), buf.data());
    return arr;
}

// Signature[] { dummy } — built once in ResolveRecoveryHandles
// (CorePatch Constant.SIGNATURE equivalent).
jobjectArray DummySignatures(JNIEnv *env) {
    return static_cast<jobjectArray>(g_dummy_sigs);
}

jstring ClassName(JNIEnv *env, jclass clazz) {
    jclass cls_cls = svutil::FindClassSafe(env, "java/lang/Class");
    if (!cls_cls) return nullptr;
    jmethodID mid = env->GetMethodID(cls_cls, "getName", "()Ljava/lang/String;");
    auto name = static_cast<jstring>(env->CallObjectMethod(clazz, mid));
    svutil::ClearIfNeeded(env);
    return name;
}

// Find a declared constructor whose parameter count matches and whose
// parameter class names match `types` ("*" matches anything).
template <typename... Names>
jobject FindCtor(JNIEnv *env, jclass clazz, Names... types) {
    constexpr size_t kCount = sizeof...(Names);
    const char *names[kCount] = {types...};
    jobjectArray ctors = svutil::DeclaredConstructors(env, clazz);
    if (!ctors || svutil::ClearIfNeeded(env)) return nullptr;
    jsize n = env->GetArrayLength(ctors);
    jobject found = nullptr;
    for (jsize i = 0; i < n && !found; ++i) {
        jobject c = env->GetObjectArrayElement(ctors, i);
        if (!c || svutil::ParameterCount(env, c) != static_cast<jint>(kCount)) {
            if (c) env->DeleteLocalRef(c);
            continue;
        }
        jobjectArray ptypes = svutil::ParameterTypes(env, c);
        bool match = ptypes != nullptr;
        for (size_t t = 0; t < kCount && match; ++t) {
            auto pt =
                static_cast<jclass>(env->GetObjectArrayElement(ptypes, static_cast<jsize>(t)));
            if (!pt) {
                match = false;
                break;
            }
            if (names[t][0] != '*') {
                jstring pt_name = ClassName(env, pt);
                std::string got = svutil::JStr(env, pt_name);
                if (pt_name) env->DeleteLocalRef(pt_name);
                if (got != names[t]) match = false;
            }
            env->DeleteLocalRef(pt);
        }
        if (ptypes) env->DeleteLocalRef(ptypes);
        if (match) {
            found = c;
        } else {
            env->DeleteLocalRef(c);
        }
    }
    env->DeleteLocalRef(ctors);
    return found;
}

jobjectArray ArgArray(JNIEnv *env, jsize count) {
    jclass obj_cls = svutil::FindClassSafe(env, "java/lang/Object");
    if (!obj_cls) return nullptr;
    jobjectArray arr = env->NewObjectArray(count, obj_cls, nullptr);
    env->DeleteLocalRef(obj_cls);
    return arr;
}

jobject GetParseResultPayload(JNIEnv *env, jobject parse_result) {
    if (!parse_result) return nullptr;
    jclass c = env->GetObjectClass(parse_result);
    jmethodID get_result = env->GetMethodID(c, "getResult", "()Ljava/lang/Object;");
    jobject payload = env->CallObjectMethod(parse_result, get_result);
    svutil::ClearIfNeeded(env);
    env->DeleteLocalRef(c);
    return payload;
}

jint ParseErrorOf(JNIEnv *env, jobject parse_result) {
    if (!parse_result) return 0;
    jclass c = env->GetObjectClass(parse_result);
    jmethodID is_error = env->GetMethodID(c, "isError", "()Z");
    if (!is_error) {
        svutil::ClearIfNeeded(env);
        env->DeleteLocalRef(c);
        return 0;
    }
    jboolean err = env->CallBooleanMethod(parse_result, is_error);
    svutil::ClearIfNeeded(env);
    if (!err) {
        env->DeleteLocalRef(c);
        return 0;
    }
    jmethodID error_code = env->GetMethodID(c, "getErrorCode", "()I");
    jint code = error_code ? env->CallIntMethod(parse_result, error_code) : 0;
    svutil::ClearIfNeeded(env);
    env->DeleteLocalRef(c);
    return code;
}

bool IsNoCertificatesThrowable(JNIEnv *env, jthrowable thrown) {
    // Pre-T: PackageParser.PackageParserException carrying error == -103,
    // possibly wrapped one level deep.
    jclass ppe = svutil::FindClassSafe(
        env, "android/content/pm/PackageParser$PackageParserException");
    if (!ppe) return false;
    jfieldID error_field = env->GetFieldID(ppe, "error", "I");
    if (!error_field) return false;
    jclass throwable_cls = svutil::FindClassSafe(env, "java/lang/Throwable");
    jmethodID get_cause =
        throwable_cls
            ? env->GetMethodID(throwable_cls, "getCause", "()Ljava/lang/Throwable;")
            : nullptr;

    // Walk the cause chain without deleting local refs: the caller still owns
    // `thrown` and everything here dies when our native frame exits.
    jthrowable cur = thrown;
    for (int depth = 0; cur && depth < 8; ++depth) {
        if (env->IsInstanceOf(cur, ppe)) {
            jint err = env->GetIntField(cur, error_field);
            svutil::ClearIfNeeded(env);
            if (err == kNoCertificates) return true;
        }
        if (!get_cause) break;
        auto next = static_cast<jthrowable>(env->CallObjectMethod(cur, get_cause));
        svutil::ClearIfNeeded(env);
        if (!next || next == cur) break;
        cur = next;
    }
    return false;
}

// Manually re-parse v1 certificates from the APK with digest enforcement
// disabled: StrictJarFile(path, verifyHashes=true, enforceScheme=false).
jobject ExtractV1Signatures(JNIEnv *env, jstring path, jobject input) {
    if (!g_jar_ctor || !g_find_entry_m || !g_load_certs_m || !g_convert_m || !path) {
        return nullptr;
    }

    jobject jar = nullptr;
    {
        jobjectArray ctor_args = ArgArray(env, 3);
        if (!ctor_args) return nullptr;
        auto yes = svlsplant::boxBoolean(env, JNI_TRUE);
        auto no = svlsplant::boxBoolean(env, JNI_FALSE);
        env->SetObjectArrayElement(ctor_args, 0, path);
        env->SetObjectArrayElement(ctor_args, 1, yes);
        env->SetObjectArrayElement(ctor_args, 2, no);
        if (yes) env->DeleteLocalRef(yes);
        if (no) env->DeleteLocalRef(no);

        jar = svutil::InvokeAny(env, g_jar_ctor, nullptr, ctor_args);
        svutil::ClearIfNeeded(env);
        env->DeleteLocalRef(ctor_args);
    }
    if (!jar) return nullptr;

    jobject signatures = nullptr;
    {
        auto manifest = env->NewStringUTF("AndroidManifest.xml");
        jobjectArray find_args = ArgArray(env, 1);
        if (find_args) env->SetObjectArrayElement(find_args, 0, manifest);
        jobject entry =
            find_args ? svutil::InvokeAny(env, g_find_entry_m, jar, find_args) : nullptr;
        svutil::ClearIfNeeded(env);
        if (manifest) env->DeleteLocalRef(manifest);
        if (find_args) env->DeleteLocalRef(find_args);

        if (entry) {
            jobject certs = nullptr;
            jobjectArray load_args = ArgArray(env, g_load_certs_pr ? 3 : 2);
            if (load_args) {
                if (g_load_certs_pr) {
                    env->SetObjectArrayElement(load_args, 0, input);
                    env->SetObjectArrayElement(load_args, 1, jar);
                    env->SetObjectArrayElement(load_args, 2, entry);
                } else {
                    env->SetObjectArrayElement(load_args, 0, jar);
                    env->SetObjectArrayElement(load_args, 1, entry);
                }
                certs = svutil::InvokeAny(env, g_load_certs_m, nullptr, load_args);
                svutil::ClearIfNeeded(env);
                if (certs && g_load_certs_pr) {
                    jobject payload = GetParseResultPayload(env, certs);
                    env->DeleteLocalRef(certs);
                    certs = payload;
                }
                env->DeleteLocalRef(load_args);
            }

            if (certs) {
                jobjectArray convert_args = ArgArray(env, 1);
                if (convert_args) {
                    env->SetObjectArrayElement(convert_args, 0, certs);
                    signatures =
                        svutil::InvokeAny(env, g_convert_m, nullptr, convert_args);
                    svutil::ClearIfNeeded(env);
                    env->DeleteLocalRef(convert_args);
                }
                env->DeleteLocalRef(certs);
            }
            env->DeleteLocalRef(entry);
        }
    }

    // close the jar file regardless of outcome
    jclass jar_cls = env->GetObjectClass(jar);
    jmethodID close_mid = env->GetMethodID(jar_cls, "close", "()V");
    if (close_mid) {
        env->CallVoidMethod(jar, close_mid);
        svutil::ClearIfNeeded(env);
    }
    env->DeleteLocalRef(jar_cls);
    env->DeleteLocalRef(jar);
    return signatures;
}

jobject NewSigningDetails(JNIEnv *env, jobject signatures) {
    if (!g_sd_ctor || !signatures) return nullptr;
    jobjectArray args = ArgArray(env, 2);
    if (!args) return nullptr;
    env->SetObjectArrayElement(args, 0, signatures);
    env->SetObjectArrayElement(args, 1, svlsplant::boxInt(env, kSchemeJarV1));
    jobject details = svutil::InvokeAny(env, g_sd_ctor, nullptr, args);
    svutil::ClearIfNeeded(env);
    env->DeleteLocalRef(args);
    return details;
}

jobject WrapWithDigests(JNIEnv *env, jobject details) {
    if (!g_sdw_ctor || !details) return details;
    jobjectArray args = ArgArray(env, 2);
    if (!args) return details;
    env->SetObjectArrayElement(args, 0, details);
    jobject wrapped = svutil::InvokeAny(env, g_sdw_ctor, nullptr, args);
    svutil::ClearIfNeeded(env);
    env->DeleteLocalRef(args);
    return wrapped ? wrapped : details;
}

jobject MakeSuccessParseResult(JNIEnv *env, jobject input, jobject details) {
    if (!input) return nullptr;
    jclass input_cls = env->GetObjectClass(input);
    jmethodID reset = env->GetMethodID(
        input_cls, "reset", "()Landroid/content/pm/parsing/result/ParseInput;");
    if (reset) env->CallObjectMethod(input, reset);
    svutil::ClearIfNeeded(env);
    jmethodID success =
        env->GetMethodID(input_cls, "success",
                         "(Ljava/lang/Object;)"
                         "Landroid/content/pm/parsing/result/ParseResult;");
    jobject result =
        success ? env->CallObjectMethod(input, success, details) : nullptr;
    svutil::ClearIfNeeded(env);
    env->DeleteLocalRef(input_cls);
    return result;
}

void ResolveRecoveryHandles(JNIEnv *env, jclass apksv, int api_level) {
    // Signature + dummy certificate array
    g_sig_cls = svutil::FindClassSafe(env, "android/content/pm/Signature");
    if (g_sig_cls) {
        g_sig_ctor = env->GetMethodID(g_sig_cls, "<init>", "([B)V");
        if (g_sig_ctor) {
            jbyteArray bytes = HexBytes(env);
            if (bytes) {
                jobject sig = env->NewObject(g_sig_cls, g_sig_ctor, bytes);
                if (sig) {
                    jobjectArray arr = env->NewObjectArray(1, g_sig_cls, sig);
                    if (arr) g_dummy_sigs = env->NewGlobalRef(arr);
                    env->DeleteLocalRef(sig);
                }
                env->DeleteLocalRef(bytes);
            }
        }
    }
    svutil::ClearIfNeeded(env);

    // SigningDetails(Signature[], int)
    const bool t_plus = api_level >= API_TIRAMISU;
    jclass sd = svutil::FindClassSafe(
        env, t_plus ? "android/content/pm/SigningDetails"
                    : "android/content/pm/PackageParser$SigningDetails");
    if (sd) {
        g_sd_ctor = FindCtor(env, sd, "*", "java.lang.Integer");
        if (!g_sd_ctor) {
            // some builds type the scheme param as plain int.class whose
            // getName() reports "int" instead of "java.lang.Integer"
            g_sd_ctor = FindCtor(env, sd, "*", "int");
        }
        if (g_sd_ctor) g_sd_ctor = env->NewGlobalRef(g_sd_ctor);
        env->DeleteLocalRef(sd);
    }
    svutil::ClearIfNeeded(env);

    // SigningDetailsWithDigests wrapper (API 29-32)
    jclass sdw = svutil::FindClassSafe(
        env, "android/util/apk/ApkSignatureVerifier$SigningDetailsWithDigests");
    if (sdw) {
        jobject ctor = FindCtor(env, sdw, "*", "*");
        if (ctor) g_sdw_ctor = env->NewGlobalRef(ctor);
        env->DeleteLocalRef(sdw);
    }
    svutil::ClearIfNeeded(env);

    // StrictJarFile(String, boolean, boolean) + findEntry
    jclass sjf = svutil::FindClassSafe(env, "android/util/jar/StrictJarFile");
    if (sjf) {
        jobject ctor = FindCtor(env, sjf, "java.lang.String", "java.lang.Boolean",
                                "java.lang.Boolean");
        if (!ctor) ctor = FindCtor(env, sjf, "java.lang.String", "boolean", "boolean");
        if (ctor) g_jar_ctor = env->NewGlobalRef(ctor);
        g_find_entry_m = svutil::FindDeclaredMethod(env, sjf, "findEntry", 1);
        if (g_find_entry_m) g_find_entry_m = env->NewGlobalRef(g_find_entry_m);
        env->DeleteLocalRef(sjf);
    }
    svutil::ClearIfNeeded(env);

    // ApkSignatureVerifier.loadCertificates / convertToSignatures
    g_load_certs_pr = t_plus;
    g_load_certs_m = svutil::FindDeclaredMethod(env, apksv, "loadCertificates",
                                                g_load_certs_pr ? 3 : 2);
    if (!g_load_certs_m && g_load_certs_pr) { // fall back across versions
        g_load_certs_m = svutil::FindDeclaredMethod(env, apksv, "loadCertificates", 2);
        g_load_certs_pr = false;
    }
    if (g_load_certs_m) g_load_certs_m = env->NewGlobalRef(g_load_certs_m);
    g_convert_m = svutil::FindDeclaredMethod(env, apksv, "convertToSignatures", 1);
    if (g_convert_m) g_convert_m = env->NewGlobalRef(g_convert_m);
    svutil::ClearIfNeeded(env);

    LOGI("recovery handles: sd_ctor=%d sdw_ctor=%d jar_ctor=%d find_entry=%d "
         "load_certs=%d(pr=%d) convert=%d dummy=%d",
         g_sd_ctor != nullptr, g_sdw_ctor != nullptr, g_jar_ctor != nullptr,
         g_find_entry_m != nullptr, g_load_certs_m != nullptr, g_load_certs_pr,
         g_convert_m != nullptr, g_dummy_sigs != nullptr);
}

// ---------------------------------------------------------------------------
// Handlers
// ---------------------------------------------------------------------------

jobject onVerifyV1(JNIEnv *env, jobjectArray args) {
    if (!g_config.bypass_signature_verification) {
        return svlsplant::callOriginal(env, args);
    }

    const jsize argc = env->GetArrayLength(args);
    const bool pr_variant = argc == 3; // ParseInput present (API 33+)
    const jint path_index = pr_variant ? 1 : 0;

    jobject original = svlsplant::callOriginal(env, args);

    jthrowable thrown = nullptr;
    jint parse_error = 0;
    if (svutil::ClearIfNeeded(env)) {
        thrown = env->ExceptionOccurred();
        env->ExceptionClear();
    } else if (pr_variant && original) {
        parse_error = ParseErrorOf(env, original);
    }

    if (!thrown && parse_error == 0) {
        return original; // genuine success
    }

    // Recover only from "no certificates", exactly like CorePatch
    bool recoverable =
        thrown ? IsNoCertificatesThrowable(env, thrown)
               : parse_error == kNoCertificates;
    if (!recoverable) {
        if (thrown) env->Throw(thrown);
        return original;
    }
    LOGI("missing v1 certificates, synthesizing signing details");

    jobject signatures = nullptr;
    if (g_config.bypass_digest_check) {
        auto path = static_cast<jstring>(env->GetObjectArrayElement(args, path_index));
        jobject input = pr_variant ? env->GetObjectArrayElement(args, 0) : nullptr;
        signatures = ExtractV1Signatures(env, path, input);
        if (path) env->DeleteLocalRef(path);
        if (input) env->DeleteLocalRef(input);
    }
    if (!signatures) signatures = DummySignatures(env);
    if (!signatures) {
        LOGE("unable to build replacement signatures");
        if (thrown) env->Throw(thrown);
        return original;
    }

    jobject details = NewSigningDetails(env, signatures);
    env->DeleteLocalRef(signatures);
    if (details) details = WrapWithDigests(env, details);
    if (!details) {
        LOGE("unable to build SigningDetails replacement");
        if (thrown) env->Throw(thrown);
        return original;
    }

    if (pr_variant) {
        jobject input = env->GetObjectArrayElement(args, 0);
        jobject ret = MakeSuccessParseResult(env, input, details);
        if (input) env->DeleteLocalRef(input);
        if (ret) return ret;
        svutil::ClearIfNeeded(env);
        LOGE("failed to reset ParseInput, returning raw details");
    }
    return details;
}

jobject onGetMinSchemeVersion(JNIEnv *env, jobjectArray args) {
    if (!g_config.bypass_signature_verification) {
        return svlsplant::callOriginal(env, args);
    }
    return svlsplant::boxInt(env, 0);
}

jobject onDigestIsEqual(JNIEnv *env, jobjectArray args) {
    if (!g_config.bypass_signature_verification) {
        return svlsplant::callOriginal(env, args);
    }
    return svlsplant::boxBoolean(env, JNI_TRUE);
}

jobject onParseVerityDigest(JNIEnv *env, jobjectArray args) {
    if (!g_config.bypass_signature_verification) {
        return svlsplant::callOriginal(env, args);
    }
    // Return the digest bytes as-is, skipping source-length validation.
    return args ? env->GetObjectArrayElement(args, 0) : nullptr;
}

jobject onSkipWhenBypassing(JNIEnv *env, jobjectArray args) {
    if (!g_config.bypass_signature_verification) {
        return svlsplant::callOriginal(env, args);
    }
    return nullptr; // skip original entirely (void targets)
}

} // namespace

namespace hooks {

void initSignatureVerificationHooks(JNIEnv *env, int api_level) {
    LOGI("Initializing signature verification hooks for API %d...", api_level);

    jclass apksv = svutil::FindClassSafe(env, "android/util/apk/ApkSignatureVerifier");
    if (!apksv) {
        LOGE("ApkSignatureVerifier not found");
        return;
    }

    ResolveRecoveryHandles(env, apksv, api_level);

    // --- register handlers ---
    for (int id = SIG_VERIFY_V1; id <= SIG_VERIFY_V1_END; ++id) {
        svlsplant::registerHandler(static_cast<svlsplant::HookId>(id), onVerifyV1);
    }
    svlsplant::registerHandler(SIG_MIN_SCHEME_VERSION, onGetMinSchemeVersion);
    svlsplant::registerHandler(MSG_DIGEST_IS_EQUAL, onDigestIsEqual);
    svlsplant::registerHandler(VERITY_PARSE_DIGEST, onParseVerityDigest);
    svlsplant::registerHandler(VERITY_INTEGRITY, onSkipWhenBypassing);
    svlsplant::registerHandler(MIN_SCHEME_ASSERT, onSkipWhenBypassing);

    // --- install ---
    int n = svutil::HookAllNamed(env, SIG_VERIFY_V1, 4, apksv, "verifyV1Signature");
    if (n > 0) {
        LOGI("hooked %d verifyV1Signature overloads", n);
    } else {
        LOGW("failed to hook verifyV1Signature");
    }

    if (isAtLeast(api_level, API_R)) {
        jmethodID min_mid = env->GetStaticMethodID(
            apksv, "getMinimumSignatureSchemeVersionForTargetSdk", "(I)I");
        svutil::ClearIfNeeded(env);
        if (min_mid &&
            svlsplant::hookStatic(env, SIG_MIN_SCHEME_VERSION, apksv,
                                  "getMinimumSignatureSchemeVersionForTargetSdk",
                                  "(I)I")) {
            LOGI("hooked getMinimumSignatureSchemeVersionForTargetSdk");
        }
    }

    jclass md = svutil::FindClassSafe(env, "java/security/MessageDigest");
    if (md && svlsplant::hookStatic(env, MSG_DIGEST_IS_EQUAL, md, "isEqual", "([B[B)Z")) {
        LOGI("hooked MessageDigest.isEqual");
    }
    if (md) env->DeleteLocalRef(md);

    jclass asbu = svutil::FindClassSafe(env, "android/util/apk/ApkSigningBlockUtils");
    if (asbu) {
        n = svutil::HookAllNamed(env, VERITY_PARSE_DIGEST, 1, asbu,
                                 "parseVerityDigestAndVerifySourceLength");
        if (n > 0) LOGI("hooked parseVerityDigestAndVerifySourceLength");
        n = svutil::HookAllNamed(env, VERITY_INTEGRITY, 1, asbu,
                                 "verifyIntegrityForVerityBasedAlgorithm");
        if (n > 0) LOGI("hooked verifyIntegrityForVerityBasedAlgorithm");
        env->DeleteLocalRef(asbu);
    }

    if (isAtLeast(api_level, API_TIRAMISU)) {
        jclass spu = svutil::FindClassSafe(env, "com/android/server/pm/ScanPackageUtils");
        if (spu) {
            n = svutil::HookAllNamed(env, MIN_SCHEME_ASSERT, 1, spu,
                                     "assertMinSignatureSchemeIsValid");
            if (n > 0) LOGI("hooked assertMinSignatureSchemeIsValid");
            env->DeleteLocalRef(spu);
        }
    }

    env->DeleteLocalRef(apksv);
    LOGI("signature verification hooks initialized for API %d", api_level);
}

} // namespace hooks
