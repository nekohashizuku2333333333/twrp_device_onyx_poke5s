#!/bin/bash
#
# Pull the vendor blobs this device tree needs out of a running Poke5S.
#
# SPDX-License-Identifier: Apache-2.0
#
# Usage:
#   ./extract-files.sh                    # via adb (root shell or recovery)
#   ./extract-files.sh /path/to/dumpdir   # from an already-pulled tree
#
# The tree ships the blobs TWRP needs for display and FBEv2 decryption. Two of
# them were never captured in the original extraction and are REQUIRED:
#   - libqtikeymaster4.so            (Keymaster 4.1 QTI implementation)
#   - vendor.qti.hardware.qseecom@1.0.so
# Without them qseecomd/keymaster cannot start and /data stays encrypted.

set -euo pipefail

DEVICE="${DEVICE:-Poke5S}"
OUT="${1:-}"
DEST="$(cd "$(dirname "$0")" && pwd)/recovery/root"

SOURCES=(
    # Decryption is mandatory for TWRP: wrapped FBEv2 keys go through
    # QSEECom + Keymaster 4.1. These two are the ones missing from the tree.
    system/lib64/libqtikeymaster4.so
    system/lib64/vendor.qti.hardware.qseecom@1.0.so
    vendor/lib64/libqtikeymaster4.so
    vendor/lib64/vendor.qti.hardware.qseecom@1.0.so

    # Display: TWRP renders straight to fbdev/DRM and does not use the QTI
    # composer service, so its ~20 private libraries are OPTIONAL. They are
    # listed for completeness and are checked with a warning, not an error.
    system/lib64/libsdmcore.so
    system/lib64/libsdmutils.so
    system/lib64/libqservice.so
    system/lib64/libqdutils.so
    system/lib64/libqdMetaData.so
    system/lib64/libdisplaydebug.so
    system/lib64/libgrallocutils.so
    system/lib64/libdisplayconfig.qti.so
    system/lib64/libgpu_tonemapper.so
    system/lib64/vendor.qti.hardware.display.composer@3.0.so
    system/lib64/libthermalclient.so
)

# Refuse to pull from an unrelated device (e.g. an emulator). Architecture is
# the cheapest reliable discriminator: this tree is arm64-only.
if [ "${1:-}" = "--verify-only" ]; then
    VERIFY_ONLY=1
    OUT=""
fi

if [ -z "$OUT" ] && [ -z "${VERIFY_ONLY:-}" ]; then
    serial="${ADB_SERIAL:-$(adb get-serialno 2>/dev/null)}"
    abi="$(adb -s "$serial" shell getprop ro.product.cpu.abi 2>/dev/null | tr -d '\r')"
    case "$abi" in
        arm64*) : ;;
        *) echo "Refusing to pull from '$serial' (ro.product.cpu.abi='${abi:-unknown}')."
           echo "Set ADB_SERIAL to the Poke5S, or pass a dump directory as the first argument."
           exit 2 ;;
    esac
    echo "Pulling from $serial ($abi)"
fi

copy_blob() {
    local rel="$1" src dst
    dst="$DEST/$rel"
    if [ -n "$OUT" ]; then
        src="$OUT/$rel"
        [ -f "$src" ] || return 1
        mkdir -p "$(dirname "$dst")"
        cp -f "$src" "$dst"
    else
        mkdir -p "$(dirname "$dst")"
        adb -s "${ADB_SERIAL:-}" pull "$rel" "$dst" >/dev/null 2>&1 || return 1
    fi
    chmod 0644 "$dst"
    echo "pulled $rel"
}

missing=0
if [ -z "${VERIFY_ONLY:-}" ]; then
    for blob in "${SOURCES[@]}"; do
        copy_blob "$blob" || true
    done
fi

echo
echo "Verifying recovery binaries resolve their NEEDED libraries..."
# Framework libraries (libc, libbase, libhidlbase, ...) are provided by the
# AOSP recovery build itself, not by device blobs. Prefer the built ramdisk
# when available, and otherwise ignore a small allowlist of AOSP names.
RAMDISK="${RAMDISK:-$DEST/../../.build/fox_11/out/target/product/$DEVICE/recovery/root}"
AOSP_LIBS="libc.so libm.so libdl.so liblog.so libutils.so libcutils.so libbase.so
libhidlbase.so libc++.so libbinder.so libhardware.so libsync.so libui.so libz.so
libEGL.so libGLESv2.so libGLESv3.so libfmq.so libprotobuf-cpp-lite.so"

# Required services for decryption. Missing NEEDED entries here are fatal.
for bin in android.hardware.keymaster@4.1-service-qti \
           vendor.qti.hardware.qseecom@1.0-service; do
    path="$DEST/system/bin/$bin"
    [ -f "$path" ] || continue
    for lib in $(readelf -d "$path" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
        found=""
        for dir in "$DEST"/system/lib64 "$DEST"/vendor/lib64 "$DEST"/vendor/lib64/hw \
                   "$RAMDISK"/system/lib64 "$RAMDISK"/vendor/lib64 "$RAMDISK"/vendor/lib64/hw; do
            [ -e "$dir/$lib" ] && found=1 && break
        done
        if [ -z "$found" ]; then
            case " $(echo $AOSP_LIBS) " in
                *" $lib "*) found=1 ;;
            esac
        fi
        [ -n "$found" ] || { echo "  MISSING $lib (needed by $bin)"; missing=1; }
    done
done

# The QTI composer service is shipped but TWRP never execs it; report its
# unresolved dependencies as informational only.
composer="$DEST/system/bin/vendor.qti.hardware.display.composer-service"
if [ -f "$composer" ]; then
    warn=0
    for lib in $(readelf -d "$composer" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
        resolved=""
        for dir in "$DEST"/system/lib64 "$DEST"/vendor/lib64 "$DEST"/vendor/lib64/hw \
                   "$RAMDISK"/system/lib64 "$RAMDISK"/vendor/lib64 "$RAMDISK"/vendor/lib64/hw; do
            [ -e "$dir/$lib" ] && resolved=1 && break
        done
        if [ -z "$resolved" ]; then
            case " $(echo $AOSP_LIBS) " in *" $lib "*) resolved=1 ;; esac
        fi
        if [ -z "$resolved" ]; then
            [ "$warn" = "0" ] && echo "  (optional) composer-service deps not shipped:"
            warn=1
            echo "    - $lib"
        fi
    done
fi

if [ "$missing" = "1" ]; then
    echo
    echo "Required decryption libraries are missing. Pull them from the device:"
    echo "  adb pull /system/lib64/libqtikeymaster4.so recovery/root/system/lib64/"
    echo "  adb pull /system/lib64/vendor.qti.hardware.qseecom@1.0.so recovery/root/system/lib64/"
    echo "(or the /vendor/lib64/ copies)"
    exit 1
fi
echo "All required dependencies resolved."
