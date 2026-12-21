#
# OrangeFox build variables for Onyx Poke5S.
#
# Sourced by the OrangeFox sync manifest when both this project and
# bootable/recovery/orangefox.mk are present.
#
# SPDX-License-Identifier: Apache-2.0
#

FDEVICE="Poke5S"

fox_get_target_device() {
    local chkdev
    chkdev=$(echo "$BASH_SOURCE" | grep -w "$FDEVICE")
    if [ -n "$chkdev" ]; then
        FOX_BUILD_DEVICE="$FDEVICE"
    else
        chkdev=$(set | grep BASH_ARGV | grep -w "$FDEVICE")
        [ -n "$chkdev" ] && FOX_BUILD_DEVICE="$FDEVICE"
    fi
}

if [ -z "${1:-}" ] && [ -z "${FOX_BUILD_DEVICE:-}" ]; then
    fox_get_target_device
fi

if [ "${1:-}" = "$FDEVICE" ] || [ "${FOX_BUILD_DEVICE:-}" = "$FDEVICE" ]; then
    export LC_ALL="C"
    export ALLOW_MISSING_DEPENDENCIES=true

    # OrangeFox packaging
    export FOX_BUILD_TYPE="Unofficial"
    export OF_USE_MAGISKBOOT=1
    export OF_USE_MAGISKBOOT_FOR_ALL_PATCHES=1
    export OF_NO_TREBLE_COMPATIBILITY_CHECK=1
    export OF_QUICK_BACKUP_LIST="/boot;/data;"
    export OF_PATCH_AVB20=1
    export OF_KEEP_DM_VERITY=1
    export OF_DONT_PATCH_ENCRYPTED_DEVICE=1

    # This device is A/B with a dynamic super partition; there is no
    # dedicated recovery partition on the stock layout.
    export FOX_AB_DEVICE=1
    export FOX_RECOVERY_SYSTEM_PARTITION="/dev/block/mapper/system"
    export FOX_RECOVERY_VENDOR_PARTITION="/dev/block/mapper/vendor"

    # Verified with `wm size` on the device: the visible EPDC panel is
    # 758x1024 @ 212 dpi (portrait, 40 Hz). The 301x769 DRM mode is the EPDC
    # internal buffer and 1024x758 is the disabled vendor dummy panel.
    export OF_SCREEN_H=1024
    export OF_SCREEN_W=758
    export OF_STATUS_H=80
    export OF_STATUS_INDENT_LEFT=48
    export OF_STATUS_INDENT_RIGHT=48
    export OF_CLOCK_POS=1

    # Keep the splash small; the recovery ramdisk is size-constrained.
    export OF_SPLASH_MAX_SIZE=104

    if [ -n "${FOX_BUILD_LOG_FILE:-}" ] && [ -f "${FOX_BUILD_LOG_FILE:-}" ]; then
        export | grep -E "^(FOX|OF_|TARGET_|TW_)" >> "$FOX_BUILD_LOG_FILE"
    fi
fi