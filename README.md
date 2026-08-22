# SVPatch

![Build Status](https://github.com/your-username/SVPatch/actions/workflows/build.yml/badge.svg)
![Latest Release](https://img.shields.io/github/v/release/your-username/SVPatch?include_prereleases)
![License](https://img.shields.io/github/license/your-username/SVPatch)

**Zygisk module to disable signature verification and allow app downgrades.** Pure native implementation - no Xposed/LSPosed required.

## Features

- ✅ **Bypass APK signature verification** (v1/v2/v3/v4)
- ✅ **Allow app downgrade installation** (INSTALL_FAILED_VERSION_DOWNGRADE)
- ✅ **Install modified APKs** (ignore invalid digest errors)
- ✅ **Overlay install with inconsistent signatures**
- ✅ **Disable verification agent**
- ✅ **Bypass permission signature checks**
- ✅ **Web UI** (KernelSU manager app)

## Requirements

- **Root** (Magisk, KernelSU, or APatch)
- **Zygisk enabled** in Magisk settings
- **Android 8-16** (API 26-36)
- **Magisk v27.0+** (27000)

## Installation

1. Download the latest `SVPatch-*.zip` from [Releases](https://github.com/your-username/SVPatch/releases)
2. Install via Magisk/KernelSU/APatch app (Modules → Install from storage)
3. **Reboot** device
4. Verify in root manager: Modules → SVPatch should show "Installed"

## Web UI (KernelSU Only)

The Web UI is integrated with **KernelSU manager app**:

1. Open **KernelSU Manager** app
2. Go to **Modules** → **SVPatch**
3. Tap **WebUI** to configure all features

For Magisk/APatch users: Configuration is via `/data/adb/modules/svpatch/config.json` (edit and reboot).

## Configuration

Edit `/data/adb/modules/svpatch/config.json` to enable/disable features:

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

**Changes require reboot** to take effect.

### KernelSU WebUI Features
- Real-time status (Module, Zygisk, Root)
- 6 feature toggles with descriptions
- Live log viewer (`logcat -s SVPatch*`)
- Save & Apply, Refresh, Reboot buttons

## Building from Source

### Prerequisites

- Android NDK r25+ (set `ANDROID_NDK_HOME` or `NDK_HOME`)
- Python 3.8+
- CMake 3.18+

### Build Commands

```bash
# Configure (generate compile_commands.json for IDE)
python build.py config [-a abi]

# Build for all ABIs
python build.py build [--clean]

# Build for specific ABI
python build.py build -a arm64-v8a

# Create Magisk module ZIP
python build.py zip

# Flash to device via ADB
python build.py flash [--reboot]

# Full build + zip + flash
python build.py all [--reboot]
```

### Output

- Libraries: `zygisk/<abi>/libSVPatch.so`
- Module ZIP: `release/SVPatch-v1.0.0-10000.zip`

## Supported ABIs

- `arm64-v8a` (ARM 64-bit)
- `armeabi-v7a` (ARM 32-bit)
- `x86` (x86 32-bit)
- `x86_64` (x86 64-bit)

## Android Version Support (API 26-36)

| Android Version | API Level | Status |
|----------------|-----------|--------|
| 8.0 (Oreo)     | 26        | ✅ |
| 8.1 (Oreo)     | 27        | ✅ |
| 9 (Pie)        | 28        | ✅ |
| 10             | 29        | ✅ |
| 11             | 30        | ✅ |
| 12/12L         | 31/32     | ✅ |
| 13             | 33        | ✅ |
| 14             | 34        | ✅ |
| 15             | 35        | ✅ |
| **16**         | **36**    | ✅ |

Version-specific hook handling for:
- `PackageParser$Package` (API 26-30) → `AndroidPackage` (API 31+)
- `PackageParser$SigningDetails` (API 26-32) → `SigningDetails` (API 33+)
- `ParseResult` API (API 33+)

## Root Solutions

| Solution | Support |
|----------|---------|
| Magisk (with Zygisk) | ✅ |
| KernelSU | ✅ (WebUI) |
| APatch | ✅ |

## How It Works

SVPatch uses **Zygisk** to inject into the Zygote process, then hooks ART methods at runtime using **LSPlant** (ART hooking framework):

### App Processes (preAppSpecialize)
- `android.util.apk.ApkSignatureVerifier` - Bypass all signature schemes (v1/v2/v3/v4)
- `android.util.jar.StrictJarFile` - Skip digest verification
- `android.content.pm.PackageParser` - Allow modified APKs

### System Server (preServerSpecialize)
- `com.android.server.pm.PackageManagerService.checkDowngrade` - Allow version downgrades
- `com.android.server.pm.PackageManagerService.isVerificationEnabled` - Disable verification
- `com.android.server.pm.PackageManagerService.doesSignatureMatchForPermissions` - Allow overlay installs

## Testing

After installation and reboot:

```bash
# Test unsigned APK install
adb install unsigned_app.apk

# Test downgrade
adb install -d older_version.apk  # -d allows downgrade

# Test modified APK
adb install modified_app.apk

# Check logs
adb logcat -s SVPatch SVPatch-SigVerify SVPatch-Downgrade SVPatch-PMS
```

## License

GPL-2.0 (same as CorePatch)

## Credits

- [topjohnwu/Magisk](https://github.com/topjohnwu/Magisk) - Zygisk framework
- [LSPosed/CorePatch](https://github.com/LSPosed/CorePatch) - Hook logic reference
- [LSPosed/LSPlant](https://github.com/LSPosed/LSPlant) - ART hooking framework
- [jmpews/Dobby](https://github.com/jmpews/Dobby) - Native hooking
- [5ec1cff/zygisk-module-template](https://github.com/5ec1cff/zygisk-module-template) - Build template
- ThePedroo's Zygisk Guide - Best practices

## Disclaimer

This module modifies system behavior. Use at your own risk. Not responsible for any damage, bootloops, or security issues.