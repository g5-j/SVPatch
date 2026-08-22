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

# Detect root manager; enforce Magisk version only under Magisk.
# KernelSU/SukiSU set $KSU, APatch sets $APATCH, neither has $MAGISK_VER_CODE.
if [ -n "$KSU" ]; then
    ui_print "- KernelSU/SukiSU detected"
    ui_print "! Needs a Zygisk implementation:"
    ui_print "!   SukiSU built-in Zygisk, or install Zygisk Next"
elif [ -n "$APATCH" ]; then
    ui_print "- APatch detected"
    ui_print "! Needs built-in Zygisk support or Zygisk Next module"
elif [ -n "$MAGISK_VER_CODE" ]; then
    if [ "$MAGISK_VER_CODE" -lt 27000 ]; then
        ui_print "! Magisk v27.0+ is required"
        abort "! Please update Magisk"
    fi
    ui_print "- Magisk v$MAGISK_VER_CODE detected"
else
    ui_print "! Unknown root manager, continuing anyway"
fi

# Check Zygisk
# Per Magisk docs, ZYGISK_ENABLED=1 is set at boot time; it is usually
# absent during installation, so warn instead of aborting.
if [ "$ZYGISK_ENABLED" = "1" ]; then
    ui_print "- Zygisk detected"
else
    ui_print "! NOTE: Zygisk state unknown at install time (set at boot)"
    ui_print "! If the module has no effect, ensure Zygisk is active:"
    ui_print "!   Magisk settings / SukiSU switch / Zygisk Next module"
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

# Copy web UI files (KernelSU WebUI - webroot/ is already in place from the ZIP)
ui_print "- Installing KernelSU WebUI..."
mkdir -p "$MODPATH/webroot"

# Helper scripts are already in $MODPATH/scripts from the ZIP
mkdir -p "$MODPATH/scripts"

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