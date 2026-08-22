#!/system/bin/sh
# SVPatch Web UI - KernelSU only
# WebUI is provided by KernelSU manager app via webroot/
# This script is a no-op for KernelSU (kept for compatibility)

MODDIR=${0%/*}
MODDIR=${MODDIR%/*}

echo "$(date): SVPatch uses KernelSU WebUI (no standalone server needed)" >> "$MODDIR/web_ui.log"
exit 0