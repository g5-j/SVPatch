#!/system/bin/sh
# SVPatch Service Script - KernelSU only
# WebUI is auto-loaded by KernelSU manager, no service needed

MODDIR=${0%/*}

echo "$(date): SVPatch KernelSU module loaded, WebUI available in KernelSU manager" >> "$MODDIR/web_ui.log"
exit 0