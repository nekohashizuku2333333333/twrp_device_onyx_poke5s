#!/system/bin/sh
# One-shot capture of the display stack, run once per recovery boot.
# Purpose: give a single file that answers "what does the kernel actually
# expose, and what did TWRP decide?" without needing dmesg or guesswork.
OUT="${1:-/tmp/poke5s-probe.log}"

{
  echo "== markers =="
  echo "date: $(date 2>/dev/null)"
  echo "POKEFIX probe phase: ${1:-early}"

  echo "== /dev (display related) =="
  ls -l /dev 2>/dev/null | grep -iE 'epdc|ebc|onyx|fb|dri|graphics' || echo "(none)"

  echo "== /dev/onyx =="
  ls -l /dev/onyx 2>/dev/null || echo "(absent)"

  echo "== /sys/class/misc =="
  ls /sys/class/misc 2>/dev/null || echo "(none)"

  echo "== /sys/class/graphics =="
  ls /sys/class/graphics 2>/dev/null || echo "(none)"

  echo "== /sys/class/drm =="
  ls /sys/class/drm 2>/dev/null || echo "(none)"

  echo "== /proc/devices =="
  grep -iE 'epdc|ebc|onyx|drm|fb' /proc/devices 2>/dev/null || echo "(no match)"

  echo "== /proc/misc =="
  cat /proc/misc 2>/dev/null || echo "(unreadable)"

  echo "== connectors =="
  for c in /sys/class/drm/card*-*; do
    [ -e "$c" ] || continue
    echo "-- $(basename "$c")"
    echo "   status: $(cat "$c/status" 2>/dev/null)"
    echo "   enabled: $(cat "$c/enabled" 2>/dev/null)"
    echo "   modes: $(cat "$c/modes" 2>/dev/null | tr '\n' ' ')"
  done

  echo "== backlight =="
  for b in /sys/class/backlight/*; do
    [ -e "$b" ] || continue
    echo "  $(basename "$b"): brightness=$(cat "$b/brightness" 2>/dev/null) max=$(cat "$b/max_brightness" 2>/dev/null)"
  done

  echo "== crtc cache =="
  cat /tmp/pokefix_crtc_id 2>/dev/null || echo "(not written yet)"

  echo "== userdata head =="
  dd if=/dev/block/by-name/userdata bs=4096 count=1 2>/dev/null | od -An -tx1 -N64 2>/dev/null || echo "(unreadable)"

  echo "== metadata =="
  ls -l /dev/block/by-name/metadata 2>/dev/null
  ls -l /metadata/vold/metadata_encryption 2>/dev/null || echo "(key dir absent)"

  echo "== device-mapper =="
  ls -l /dev/block/dm-* 2>/dev/null || echo "(none)"
  cat /proc/maps 2>/dev/null | head -0
  dmsetup list 2>/dev/null || echo "(dmsetup unavailable)"

  echo "== props =="
  for p in ro.boot.dtbo_idx ro.boot.dtb_idx ro.hardware ro.minui.pixel_format \
           ro.surface_flinger.primary_display_orientation ro.crypto.state; do
    echo "  $p=$(getprop $p 2>/dev/null)"
  done
} > "$OUT" 2>&1
chmod 0644 "$OUT"
