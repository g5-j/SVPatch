#!/system/bin/sh
# SVPatch Web UI Launcher - KernelSU only

# For KernelSU, the WebUI is accessed through the KernelSU manager app
# Open KernelSU app -> Modules -> SVPatch -> WebUI

echo "Opening SVPatch WebUI in KernelSU manager..."

# Try to open KernelSU manager module detail page
am start -n com.kernelsu.manager/.ui.module.ModuleDetailActivity \
  --es module_id svpatch \
  >/dev/null 2>&1 || true

# Fallback: try to open KernelSU main activity
am start -n com.kernelsu.manager/.ui.MainActivity >/dev/null 2>&1 || true

echo "SVPatch WebUI: Open KernelSU app -> Modules -> SVPatch"