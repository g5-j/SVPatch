# Project Overview

- **Project Name:** SVPatch
- **Tech Stack:** C++17 (Native NDK), Python build scripts, Shell scripts (KernelSU WebUI), Zygisk Framework
- **Target OS:** Android 8.0 - 16+ (API 26 - 36)
- **Supported ABIs:** `arm64-v8a`, `armeabi-v7a`, `x86`, `x86_64`

## Architecture & Design

SVPatch is a pure native Zygisk module designed to bypass APK signature verification, digest checks, version downgrade restrictions, and permission signature checks across Android versions without requiring Xposed/LSPosed.

### Key Components

- **Zygisk Module (`SVPatch.cpp`):** Hooks into `system_server` during `preServerSpecialize`. Bypasses app-level specialization to minimize overhead.
- **Hook Engine (LSPlant + Dobby):** Native ART hooking framework (`LSPlant`) combined with inline native function hooking (`Dobby`).
- **Hooks Subsystem (`module/src/main/jni/hooks/`):**
  - `signature_verification.cpp`: Overrides `ApkSignatureVerifier` & signature check flows.
  - `downgrade_bypass.cpp`: Patches `PackageManagerService` / `PackageManagerServiceUtils` downgrade logic.
  - `apk_verifier.cpp`: Handles strict JAR digest and capability checks.
  - `package_manager.cpp`: Disables verification agent and bypasses permission signature matching.
- **Build Automation (`build.py`):** Python build system handling NDK configuration, cross-compilation across 4 ABIs, packaging Magisk/KernelSU module ZIPs, and ADB deployment.
- **Web UI & Shell Integration (`module/scripts/`):** KernelSU Web UI integration and fallback config handling via `/data/adb/modules/svpatch/config.json`.