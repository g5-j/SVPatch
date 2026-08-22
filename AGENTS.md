# SVPatch Development Guide

## Project Overview

Zygisk module that disables Android APK signature verification and allows app downgrades. Native C++ implementation using LSPlant (ART hooking) and Dobby (native hooking). Targets Android 8-16+ (API 26-36).

## Build System

**Primary build tool:** `build.py` (Python-based, wraps CMake)

### Build Commands

```bash
# Setup: requires Android NDK r25+ (set ANDROID_NDK_HOME or NDK_HOME)
python build.py config [-a abi]          # Generate compile_commands.json for IDE
python build.py build [--clean]          # Build all ABIs
python build.py build -a arm64-v8a      # Build single ABI
python build.py zip                      # Create Magisk module ZIP
python build.py flash [--reboot]        # Flash to device via ADB
python build.py all [--reboot]          # Full build + zip + flash
```

### Build Outputs

- Libraries: `zygisk/<abi>/libSVPatch.so`
- Module ZIP: `release/SVPatch-v1.0.0-10000.zip`

### CI/CD

GitHub Actions workflow (`.github/workflows/build.yml`) builds each ABI separately, then packages ZIP. Triggers on push to main/master and tags `v*`.

## Architecture

### Native Code Structure

```
module/src/main/jni/
├── CMakeLists.txt          # Build configuration
├── SVPatch.cpp             # Main Zygisk module entry point
├── hooks/
│   ├── hooks.h             # Hook declarations, API level constants
│   ├── signature_verification.cpp  # ApkSignatureVerifier hooks
│   ├── apk_verifier.cpp    # StrictJarFile/digest hooks
│   ├── downgrade_bypass.cpp # PackageManagerService.downgrade hooks
│   └── package_manager.cpp # Verification agent/permission hooks
├── lsplant.cpp/.h          # LSPlant integration
├── dobby.h                 # Dobby hooking library
└── zygisk.hpp              # Zygisk API
```

### Key Implementation Details

- **Entry point:** `SVPatchModule` class in `SVPatch.cpp` (registered via `REGISTER_ZYGISK_MODULE`)
- **Hook installation:** Separate paths for app processes (`preAppSpecialize`) and system_server (`preServerSpecialize`)
- **API level handling:** Version-specific hooks in each file using `hooks::isAtLeast(api_level, API_*)` helpers
- **Config loading:** Parsed from `/data/adb/modules/svpatch/config.json` via `/proc/self/fd/<fd>/config.json`
- **Dependencies:** LSPlant and Dobby symbols resolved at runtime by Zygote (not linked statically)

### Hook Categories

1. **Signature verification** (app processes): `ApkSignatureVerifier` v1/v2/v3/v4
2. **Digest verification** (app processes): `StrictJarFile` digest checks
3. **Downgrade bypass** (system_server): `PackageManagerService.checkDowngrade`
4. **Verification agent** (system_server): `PackageManagerService.isVerificationEnabled`
5. **Permission signatures** (system_server): `PackageManagerService.doesSignatureMatchForPermissions`

### Zygisk Best Practices (official guidelines)

- **zygisk.hpp:** Vendored copy of official API v5 (`module/jni/zygisk.hpp`), byte-identical to upstream. Never modify it; replace with a fresh upstream copy when bumping API versions. API v5 requires Magisk 27000+ — matches `minMagisk` in `module.prop`
- **Never request `DLCLOSE_MODULE_LIBRARY`:** Our LSPlant hooks point into our own `.so`; if Zygote dlcloses the library after specialization, hooked methods jump into unmapped memory and crash. Only safe for modules that install no persistent hooks
- **Lazy initialization:** `onLoad` only stores `Api*`/`JNIEnv*`. Dobby init, LSPlant init, config parsing, and API-level detection happen inside `installAppHooks`/`installSystemServerHooks`, so unhooked app forks pay zero cost
- **Per-fork logging:** Use `LOGD` in `onLoad`/`preAppSpecialize`/`preServerSpecialize` (runs in every process); `LOGI` is reserved for one-time hook installation events
- **STL policy:** Official sample says avoid NDK STL or use its self-contained libcxx submodule. We use NDK default `c++_static`, mitigated by `-fvisibility=hidden -fvisibility-inlines-hidden -Wl,--exclude-libs,ALL` so libc++ symbols never leak into host processes. If symbol conflicts ever appear on device, vendor the zygisk-module-sample `libcxx` submodule instead
- **Module layout on device:** Flat `zygisk/<abi>.so` files; scripts use `MODDIR=${0%/*}`

## Development Workflow

### Testing on Device

```bash
# Install unsigned APK
adb install unsigned_app.apk

# Test downgrade
adb install -d older_version.apk

# Check logs
adb logcat -s SVPatch SVPatch-SigVerify SVPatch-Downgrade SVPatch-PMS
```

### Configuration

Edit `/data/adb/modules/svpatch/config.json` and reboot:

```json
{
  "bypass_signature_verification": true,
  "allow_downgrade": true,
  "bypass_digest_check": true,
  "use_previous_signatures": true,
  "disable_verification_agent": true,
  "bypass_permission_signature_check": true
}
```

## Common Pitfalls

- **NDK not found:** Set `ANDROID_NDK_HOME`, `NDK_HOME`, or `ANDROID_NDK_ROOT` environment variable
- **Linker errors:** LSPlant/Dobby symbols are resolved at runtime; do not link `-lzygisk`
- **API level mismatches:** Always check `hooks.h` for version constants before implementing new hooks
- **Gradle not used for native builds:** The `build.gradle.kts` files exist but native compilation is handled by `build.py` + CMake directly
- **Module ZIP packaging:** Must include `META-INF/com/google/android/{update-binary,updater-script}` (official `module_installer.sh` + `#MAGISK`), `module.prop`, `customize.sh`, `config.json`, `service.sh` at zip root, `scripts/`, `webroot/`, and **flat** `zygisk/<abi>.so` files (official Zygisk layout — NOT `zygisk/<abi>/libSVPatch.so`). CMake must emit `libSVPatch.so` (`PREFIX "lib"`); build.py renames to `<abi>.so`. Never ship a zip with missing ABIs — `build.py zip` fails on purpose
- **ZYGISK_ENABLED check:** Value is `1` per Magisk docs, and it is absent during installation (set at boot) — customize.sh warns, never aborts
- **Manager detection in customize.sh:** Only `$MAGISK_VER_CODE` exists on Magisk; KernelSU/SukiSU set `$KSU` and APatch sets `$APATCH`. Never do numeric comparisons against `$MAGISK_VER_CODE` unguarded — `[ "" -lt 27000 ]` fails on KernelSU and aborts installation. Enforce version checks only when `$MAGISK_VER_CODE` is non-empty

## File Locations

- **Module config:** `module/config.json` (default config)
- **Web UI:** `webroot/` (HTML/JS/CSS for KernelSU manager)
- **Scripts:** `scripts/` (service.sh, web_ui.sh, open_ui.sh)
- **Magisk module root:** `module/` (contains build.gradle.kts for Android library, though native build bypasses Gradle)

## Quick Reference

- **Minimum Magisk version:** 27000 (v27.0+)
- **Zygisk required:** Yes, must be enabled in Magisk settings
- **Supported root solutions:** Magisk, KernelSU (with WebUI), APatch
- **License:** GPL-2.0 (same as CorePatch)
