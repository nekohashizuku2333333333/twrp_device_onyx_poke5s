#!/bin/bash
#
# Reproducible OrangeFox build helper for Onyx Poke5S.
#
# SPDX-License-Identifier: Apache-2.0
#
# Usage:
#   ./build-orangefox.sh                 # build using the existing tree
#   ORANGEFOX_TREE=/path ./build-orangefox.sh
#
# Why this wrapper exists
# -----------------------
# 1. `lunch` prints diagnostics to stdout. When it is called inside $(...) or
#    with stdout redirected, TARGET_PRODUCT is lost and the build silently
#    falls back to aosp_arm, which then fails with
#    "Could not find ui.xml for TW_THEME: not set". We therefore set the
#    product environment explicitly instead of relying on lunch.
# 2. OrangeFox's OrangeFox_A11.sh reads build variables back from
#    /tmp/<device>/fox_env.sh, which is written by printconfig. That file must
#    exist in the same shell invocation as the build, so we generate it here.
# 3. AOSP 11 scripts call `python` (bare name) in several places, so a
#    python -> python3 shim is provided when only python3 exists.

# NOTE: no `set -e`/`set -u` here. AOSP's build/envsetup.sh is not
# errexit/nounset safe (it reads unset ZSH_VERSION, $1, ...), and enabling
# either flag makes `source build/envsetup.sh` abort silently.
set -o pipefail

DEVICE=Poke5S
PRODUCT=twrp_${DEVICE}
VARIANT=eng
TREE="${ORANGEFOX_TREE:-$(cd "$(dirname "$0")" && pwd)/.build/fox_11}"

if [ ! -d "$TREE/build/make" ]; then
    echo "No Android tree at: $TREE" >&2
    echo "Set ORANGEFOX_TREE to an OrangeFox fox_11 checkout." >&2
    exit 1
fi

# python shim
SHIM_DIR="$(dirname "$TREE")/toolbin"
mkdir -p "$SHIM_DIR"
if ! command -v python >/dev/null 2>&1; then
    ln -sf "$(command -v python3)" "$SHIM_DIR/python"
fi
export PATH="$SHIM_DIR:$PATH"

# repo tool needs a writable HOME below the (read-only) user home
export HOME="$(dirname "$TREE")/repo_home"
export XDG_CONFIG_HOME="$HOME/.config"
mkdir -p "$XDG_CONFIG_HOME"

export LC_ALL=C
export ALLOW_MISSING_DEPENDENCIES=true

# Sync the device tree into the Android tree so this directory is the single
# source of truth for BoardConfig, fstab, init rc and blobs.
DEST="$TREE/device/onyx/$DEVICE"
mkdir -p "$(dirname "$DEST")"
rsync -a --delete --exclude .git --exclude .build "./" "$DEST/"

# Carry the TWRP DRM fix. Recovery must pick the real EPDC DSI connector:
# on this device DSI-1 is a vendor dummy panel that Android leaves disabled and
# DSI-2 is the real panel. Upstream picks the first connected connector.
PATCH_DIR="$(cd "$(dirname "$0")" && pwd)/patches"
if [ -d "$PATCH_DIR" ]; then
    # Re-apply patches on top of a pristine copy so an updated patch always
    # lands. Recover the pristine file by reverse-applying every patch that can
    # still be reversed, then apply forward.
    # Patches under bootable/recovery use paths relative to that directory
    # (a/minuitwrp/..., a/partition.cpp). Patches for any other project use
    # paths relative to the tree root (a/hardware/..., a/bootable/recovery/...).
    patch_root_for() {
        case "$(grep -m1 '^--- a/' "$1" | sed 's|^--- a/||')" in
            minuitwrp/*|minui/*|crypto/*|gui/*|partition.cpp|partitionmanager.cpp|twrp.cpp|openrecoveryscript.cpp)
                echo "$TREE/bootable/recovery" ;;
            *)
                echo "$TREE" ;;
        esac
    }

    for p in "$PATCH_DIR"/*.patch; do
        [ -e "$p" ] || continue
        root="$(patch_root_for "$p")"
        while patch -d "$root" -p1 -R -f -s --dry-run < "$p" >/dev/null 2>&1; do
            patch -d "$root" -p1 -R -f -s < "$p" >/dev/null 2>&1 || break
        done
    done
    for p in "$PATCH_DIR"/*.patch; do
        [ -e "$p" ] || continue
        root="$(patch_root_for "$p")"
        echo "applying: $(basename "$p")"
        if ! patch -d "$root" -p1 -f -s < "$p"; then
            echo "FAILED to apply $(basename "$p")" >&2
            exit 1
        fi
    done
fi

cd "$TREE"

# shellcheck disable=SC1091
source build/envsetup.sh >/dev/null
if ! declare -F get_build_var >/dev/null; then
    echo "build/envsetup.sh failed to load from $TREE" >&2
    exit 1
fi

# Select the product without parsing lunch's stdout.
export TARGET_PRODUCT="$PRODUCT"
export TARGET_BUILD_VARIANT="$VARIANT"
export TARGET_BUILD_TYPE=release
unset TARGET_PLATFORM_VERSION
set_stuff_for_environment >/dev/null 2>&1

if [ "$(get_build_var TARGET_PRODUCT)" != "$PRODUCT" ]; then
    echo "Product selection failed: got '$(get_build_var TARGET_PRODUCT)'" >&2
    exit 1
fi

# Materialise /tmp/<device>/fox_env.sh for vendor/recovery/OrangeFox_A11.sh.
mkdir -p "/tmp/$DEVICE"
printconfig >/dev/null 2>&1

# Recovery's ramdisk libraries are copied by the `relink_libraries` phony
# target, which only runs once (it leaves a -timestamp). An incremental rebuild
# after changing libminuitwrp therefore keeps the OLD copy in recovery.img while
# system/lib64 gets the new one, and the DRM fix silently never ships.
#
# Compare the compiled intermediate (which is always up to date at this point,
# before the build) against the installed ramdisk copy, and drop the stamps
# whenever they differ.
PRODUCT_OUT="$TREE/out/target/product/$DEVICE"
INTERMEDIATE_LIB="$TREE/out/target/product/$DEVICE/obj/SHARED_LIBRARIES/libminuitwrp_intermediates/libminuitwrp.so"
ROOT_LIB="$PRODUCT_OUT/recovery/root/system/lib64/libminuitwrp.so"
NEWEST_SRC=$(ls -t "$TREE"/bootable/recovery/minuitwrp/*.cpp 2>/dev/null | head -1)

refresh_ramdisk_libs() {
    local built="$1" installed="$2"
    [ -f "$built" ] || return 0
    [ -f "$installed" ] || return 0
    if ! cmp -s "$built" "$installed"; then
        echo "refreshing recovery ramdisk libraries (libminuitwrp changed)"
        rm -f "$PRODUCT_OUT/recovery/root/relink_libraries-timestamp" \
              "$PRODUCT_OUT/recovery/root/relink_binaries-timestamp" \
              "$installed"
        return 1
    fi
    return 0
}

REFRESH=0
refresh_ramdisk_libs "$INTERMEDIATE_LIB" "$ROOT_LIB" || REFRESH=1
# Also force a refresh when any minuitwrp source is newer than the installed copy.
if [ -f "$NEWEST_SRC" ] && [ -f "$ROOT_LIB" ] && [ "$NEWEST_SRC" -nt "$ROOT_LIB" ]; then
    echo "refreshing recovery ramdisk libraries (source newer)"
    rm -f "$PRODUCT_OUT/recovery/root/relink_libraries-timestamp" \
          "$PRODUCT_OUT/recovery/root/relink_binaries-timestamp" \
          "$ROOT_LIB"
    REFRESH=1
fi

# Make every build self-identifying: the recovery banner prints
# TW_DEVICE_VERSION, so embed a short fingerprint of the display patch.
STAMP=$(sha256sum "$PATCH_DIR"/*.patch 2>/dev/null | sha256sum | cut -c1-8)
if [ -n "$STAMP" ]; then
    sed -i "s/^TW_DEVICE_VERSION :=.*/TW_DEVICE_VERSION := NSZ-${STAMP}/" \
        "$TREE/device/onyx/$DEVICE/BoardConfig.mk"
    echo "device version stamp: NSZ-${STAMP}"
    # Record the stamp next to the artifact so it is easy to confirm which
    # patch revision a flashed image contains.
    echo "patch stamp NSZ-${STAMP}" > "$TREE/out/target/product/$DEVICE/patch_stamp.txt"
fi

echo "Building $PRODUCT ($VARIANT) from $TREE"
mka recoveryimage -j"${JOBS:-8}" "$@"
rc=$?
if [ "$rc" -ne 0 ]; then
    echo "Build failed with status $rc" >&2
    exit "$rc"
fi

echo
echo "Artifacts:"
ls -l "out/target/product/$DEVICE"/OrangeFox-*.img \
      "out/target/product/$DEVICE"/OrangeFox-*.zip 2>/dev/null || true