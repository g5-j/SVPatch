#!/usr/bin/env python3
"""
SVPatch Build Script
Based on 5ec1cff/zygisk-module-template
"""

import os
import sys
import subprocess
import shutil
import json
import argparse
from pathlib import Path

# Project paths
ROOT_DIR = Path(__file__).parent.absolute()
MODULE_DIR = ROOT_DIR / "module"
JNI_DIR = MODULE_DIR / "src" / "main" / "jni"
BUILD_DIR = ROOT_DIR / "build"
RELEASE_DIR = ROOT_DIR / "release"
ZYGISK_DIR = ROOT_DIR / "zygisk"

# Supported ABIs
ABIS = ["arm64-v8a", "armeabi-v7a", "x86", "x86_64"]

# Default ABI
DEFAULT_ABI = "arm64-v8a"

def run_cmd(cmd, cwd=None, env=None):
    """Run command and return result"""
    print(f"Running: {cmd}")
    result = subprocess.run(cmd, shell=True, cwd=cwd, env=env, capture_output=True, text=True)
    if result.returncode != 0:
        print(f"Error: {result.stderr}")
        return False
    if result.stdout:
        print(result.stdout)
    return True

def setup_ndk():
    """Setup NDK path"""
    ndk_path = os.environ.get("ANDROID_NDK_HOME") or os.environ.get("NDK_HOME") or os.environ.get("ANDROID_NDK_ROOT")
    if not ndk_path:
        # Try default locations
        possible_paths = [
            "/opt/android-ndk",
            "/usr/local/android-ndk",
            "/usr/local/lib/android/sdk/ndk",
            os.path.expanduser("~/Android/Sdk/ndk"),
            os.path.expanduser("~/Library/Android/sdk/ndk"),
        ]
        for path in possible_paths:
            if os.path.exists(path):
                # Find latest version
                versions = sorted([d for d in os.listdir(path) if os.path.isdir(os.path.join(path, d))])
                if versions:
                    ndk_path = os.path.join(path, versions[-1])
                    break

    if not ndk_path or not os.path.exists(ndk_path):
        print("Error: NDK not found. Set ANDROID_NDK_HOME, NDK_HOME, or ANDROID_NDK_ROOT")
        return None

    print(f"Using NDK: {ndk_path}")
    return ndk_path

def build_abi(abi, ndk_path, clean=False):
    """Build for specific ABI"""
    print(f"\n=== Building for {abi} ===")

    build_abi_dir = BUILD_DIR / abi
    if clean and build_abi_dir.exists():
        shutil.rmtree(build_abi_dir)

    build_abi_dir.mkdir(parents=True, exist_ok=True)

    # CMake configure
    cmake_cmd = [
        "cmake",
        f"-DCMAKE_TOOLCHAIN_FILE={ndk_path}/build/cmake/android.toolchain.cmake",
        f"-DANDROID_ABI={abi}",
        "-DANDROID_PLATFORM=android-26",
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
        str(JNI_DIR)
    ]

    if not run_cmd(" ".join(cmake_cmd), cwd=build_abi_dir):
        return False

    # Build
    if not run_cmd("cmake --build . --config Release -j$(nproc)", cwd=build_abi_dir):
        return False

    # Copy library to zygisk directory
    # Zygisk requires flat naming: zygisk/<abi>.so (NOT zygisk/<abi>/libSVPatch.so)
    lib_src = build_abi_dir / "libSVPatch.so"
    lib_dst = ZYGISK_DIR / f"{abi}.so"
    lib_dst.parent.mkdir(parents=True, exist_ok=True)

    if lib_src.exists():
        shutil.copy2(lib_src, lib_dst)
        print(f"Copied {lib_src} -> {lib_dst}")
    else:
        print(f"Error: Library not found at {lib_src}")
        return False

    return True

def build_all(ndk_path, clean=False):
    """Build for all ABIs"""
    for abi in ABIS:
        if not build_abi(abi, ndk_path, clean):
            return False
    return True

def create_module_zip():
    """Create Magisk module ZIP"""
    print("\n=== Creating Magisk Module ZIP ===")

    RELEASE_DIR.mkdir(parents=True, exist_ok=True)

    # Module version from module.prop
    version = "1.0.0"
    version_code = "10000"
    module_prop = ROOT_DIR / "module.prop"
    if module_prop.exists():
        with open(module_prop) as f:
            for line in f:
                if line.startswith("version="):
                    version = line.split("=")[1].strip()
                elif line.startswith("versionCode="):
                    version_code = line.split("=")[1].strip()

    zip_name = f"SVPatch-{version}-{version_code}.zip"
    zip_path = RELEASE_DIR / zip_name

    # Remove old zip
    if zip_path.exists():
        zip_path.unlink()

    # Create zip
    import zipfile
    with zipfile.ZipFile(zip_path, 'w', zipfile.ZIP_DEFLATED) as zf:
        # Add META-INF (required for Magisk/KernelSU/APatch install)
        meta_dir = ROOT_DIR / "META-INF"
        for file_path in sorted(meta_dir.rglob("*")):
            if file_path.is_file():
                rel_path = file_path.relative_to(ROOT_DIR)
                zf.write(file_path, str(rel_path))
        # Add module.prop
        zf.write(module_prop, "module.prop")
        # Add customize.sh
        zf.write(ROOT_DIR / "customize.sh", "customize.sh")
        # Add default config
        config_path = MODULE_DIR / "config.json"
        if config_path.exists():
            zf.write(config_path, "config.json")
        else:
            print("Warning: config.json not found")
        # Add service.sh at module root (Magisk/KSU auto-run $MODDIR/service.sh)
        service_sh = MODULE_DIR / "scripts" / "service.sh"
        if service_sh.exists():
            zf.write(service_sh, "service.sh")
        else:
            print("Warning: service.sh not found")
        # Add helper scripts
        for script in ["web_ui.sh", "open_ui.sh"]:
            script_path = MODULE_DIR / "scripts" / script
            if script_path.exists():
                zf.write(script_path, f"scripts/{script}")
            else:
                print(f"Warning: Missing script {script}")
        # Add webroot
        webroot_dir = MODULE_DIR / "webroot"
        if webroot_dir.exists():
            for file_path in webroot_dir.rglob("*"):
                if file_path.is_file():
                    rel_path = file_path.relative_to(MODULE_DIR)
                    zf.write(file_path, str(rel_path))
        else:
            print("Warning: webroot directory not found")
        # Add zygisk libraries (flat <abi>.so layout per Zygisk guidelines)
        missing_libs = []
        for abi in ABIS:
            lib_path = ZYGISK_DIR / f"{abi}.so"
            if lib_path.exists():
                zf.write(lib_path, f"zygisk/{abi}.so")
            else:
                print(f"Warning: Missing library for {abi}")
                missing_libs.append(abi)

    if missing_libs:
        zip_path.unlink()
        print(f"Error: Module ZIP not created - missing libraries: {', '.join(missing_libs)}")
        print("Run 'python3 build.py build' first to compile all ABIs.")
        return False

    print(f"Created: {zip_path}")
    return True

def flash_module(zip_path=None, reboot=False):
    """Flash module to device via ADB"""
    if not zip_path:
        # Find latest zip
        zips = sorted(RELEASE_DIR.glob("SVPatch-*.zip"))
        if not zips:
            print("Error: No module zip found. Run 'build' first.")
            return False
        zip_path = zips[-1]

    print(f"Flashing {zip_path}...")

    # Push to device
    if not run_cmd(f"adb push {zip_path} /sdcard/Download/"):
        return False

    # Install via Magisk
    if not run_cmd(f"adb shell su -c 'magisk --install-module /sdcard/Download/{zip_path.name}'"):
        return False

    if reboot:
        run_cmd("adb reboot")

    return True

def config_command(args):
    """Generate compile_commands.json for IDE support"""
    ndk_path = setup_ndk()
    if not ndk_path:
        return False

    abi = args.abi or DEFAULT_ABI
    build_abi_dir = BUILD_DIR / abi

    if not build_abi_dir.exists():
        if not build_abi(abi, ndk_path):
            return False

    # Copy compile_commands.json to root
    compile_commands = build_abi_dir / "compile_commands.json"
    if compile_commands.exists():
        shutil.copy2(compile_commands, ROOT_DIR / "compile_commands.json")
        print(f"Generated compile_commands.json for {abi}")
    else:
        print("Warning: compile_commands.json not found")

    return True

def main():
    parser = argparse.ArgumentParser(description="SVPatch Build Script")
    subparsers = parser.add_subparsers(dest="command", help="Commands")

    # config command
    config_parser = subparsers.add_parser("config", help="Generate compile_commands.json")
    config_parser.add_argument("-a", "--abi", choices=ABIS, help="Target ABI")

    # build command
    build_parser = subparsers.add_parser("build", help="Build module")
    build_parser.add_argument("-a", "--abi", choices=ABIS, help="Target ABI (default: all)")
    build_parser.add_argument("--clean", action="store_true", help="Clean build")

    # zip command
    subparsers.add_parser("zip", help="Create Magisk module ZIP")

    # flash command
    flash_parser = subparsers.add_parser("flash", help="Flash module to device")
    flash_parser.add_argument("--reboot", action="store_true", help="Reboot after flash")

    # all command
    all_parser = subparsers.add_parser("all", help="Build, zip, and flash")
    all_parser.add_argument("--reboot", action="store_true", help="Reboot after flash")

    args = parser.parse_args()

    if not args.command:
        parser.print_help()
        return 1

    ndk_path = setup_ndk()
    if not ndk_path and args.command in ["build", "all", "config"]:
        return 1

    success = True

    if args.command == "config":
        success = config_command(args)
    elif args.command == "build":
        if args.abi:
            success = build_abi(args.abi, ndk_path, args.clean)
        else:
            success = build_all(ndk_path, args.clean)
    elif args.command == "zip":
        success = create_module_zip()
    elif args.command == "flash":
        success = flash_module(reboot=args.reboot)
    elif args.command == "all":
        success = build_all(ndk_path)
        if success:
            success = create_module_zip()
        if success:
            success = flash_module(reboot=args.reboot)

    return 0 if success else 1

if __name__ == "__main__":
    sys.exit(main())