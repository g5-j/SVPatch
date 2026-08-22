#!/system/bin/sh
# SVPatch - Magisk/KernelSU/APatch module customize.sh

# Module information
MODID=svpatch
MODNAME=SVPatch
MODVERSION=v1.0.0

# Logging
ui_print "*******************************"
ui_print "  $MODNAME $MODVERSION"
ui_print "  Pure Zygisk Signature Bypass"
ui_print "*******************************"
ui_print " "

# Check Magisk version
if [ "$MAGISK_VER_CODE" -lt 27000 ]; then
    ui_print "! Magisk v27.0+ is required"
    abort "! Please update Magisk"
fi

# Check Zygisk
if [ "$ZYGISK_ENABLED" != "true" ]; then
    ui_print "! Zygisk is not enabled"
    ui_print "! Please enable Zygisk in Magisk settings and reboot"
    abort "! Zygisk required"
fi

ui_print "- Installing $MODNAME..."

# Create config file if not exists
CONFIG_FILE="$MODPATH/config.json"
if [ ! -f "$CONFIG_FILE" ]; then
    ui_print "- Creating default config..."
    cat > "$CONFIG_FILE" << 'EOF'
{
  "bypass_signature_verification": true,
  "allow_downgrade": true,
  "bypass_digest_check": true,
  "use_previous_signatures": true,
  "disable_verification_agent": true,
  "bypass_permission_signature_check": true
}
EOF
fi

# Copy web UI files (KernelSU WebUI - webroot/)
ui_print "- Installing KernelSU WebUI..."
mkdir -p "$MODPATH/webroot"
# Copy from module's webroot (already included in zip)
if [ -d "$MODPATH/../webroot" ]; then
    cp -r "$MODPATH/../webroot/"* "$MODPATH/webroot/" 2>/dev/null || true
fi

# Copy scripts (KernelSU compatibility)
mkdir -p "$MODPATH/scripts"
cp "$MODPATH/../scripts/open_ui.sh" "$MODPATH/scripts/" 2>/dev/null || true
chmod +x "$MODPATH/scripts/open_ui.sh"

ui_print "- Module installed successfully"
ui_print " "
ui_print "Features enabled:"
ui_print "  - Bypass APK signature verification (v1/v2/v3/v4)"
ui_print "  - Allow app downgrade installation"
ui_print "  - Bypass digest check for modified APKs"
ui_print "  - Use previous signatures for overlay installs"
ui_print "  - Disable verification agent"
ui_print "  - Bypass permission signature checks"
ui_print "  - Web UI (KernelSU): Open in KernelSU manager app"
ui_print " "
ui_print "Configuration: $CONFIG_FILE"
ui_print "Open UI: sh /data/adb/modules/svpatch/scripts/open_ui.sh"
ui_print " "
ui_print "Note: Requires reboot to take effect"

# Set permissions
set_perm_recursive $MODPATH 0 0 0755 0644