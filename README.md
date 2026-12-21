# OrangeFox / TWRP device tree — Onyx BOOX Poke5S (Poke5S)

Device: Onyx BOOX Poke5S
SoC: Qualcomm Bengal / SM6115 (`bengal`, `scuba`-family DTB)
Panel: 1072×1448 e-ink (EPDC)
Kernel: prebuilt `4.19.157-perf-g833f7eb11325-dirty`
Target: OrangeFox `fox_11.0` (Android 11 minimal manifest)

Build:

```sh
./build-orangefox.sh                 # uses ./.build/fox_11
ORANGEFOX_TREE=/path/to/fox_11 ./build-orangefox.sh
```

Outputs `out/target/product/Poke5S/OrangeFox-Unofficial-Poke5S.{img,zip}`.

---

## 交接与后续开发

**接手请先看 [`docs/HANDOFF.md`](docs/HANDOFF.md)** —— 当前进度、已修复的缺陷、
剩余工作、EDL 救援流程、最短上手路径。其余专项文档见
[`docs/README.md`](docs/README.md)：

- [`docs/DISPLAY-NOTES.md`](docs/DISPLAY-NOTES.md) — EPDC / msm_drm 技术细节
- [`docs/DECRYPT-NOTES.md`](docs/DECRYPT-NOTES.md) — FBEv2 解密链现状
- [`docs/BUILD-ENV.md`](docs/BUILD-ENV.md) — 从零搭构建环境

> 当前版本标记 `POKEFIX-drm-select-v104`。显示链路拓扑已与出厂一致，但
> `buffer_fd` 登记与 `/data` 解密仍未完成，详见交接文档。

以下为历次调试的详细记录（按时间顺序，保留原始分析过程）。

---

## 1. Display: why DRM never opened

### Ground truth measured on the device (Android 11, 2026-12-16)

```
/sys/class/drm/card0-DSI-1   connected  enabled=disabled   modes: 1024x758x40x34753cmd
/sys/class/drm/card0-DSI-2   connected  enabled=enabled    modes: 301x769x90x21413vid

/sys/class/backlight/panel0-backlight  brightness=13   (/soc/5e00000.qcom,mdss_mdp)  <- dummy
/sys/class/backlight/panel1-backlight  brightness=255  (/soc/5e00000.qcom,mdss_mdp)  <- real panel
/sys/class/backlight/onyx_bl_br        brightness=0    (lm3630a frontlight)
/sys/class/backlight/onyx_bl_ct        brightness=0

wm size = Physical size: 758x1024   wm density = 212
```

Other facts:

- `card0` is driven by `msm_drm` (`OF_COMPATIBLE=qcom,sde-kms`).
- There is **no `/dev/fb*` and no `/sys/class/graphics`**: the EPDC path does not
  register a classic framebuffer as far as userspace is concerned. Only DRM.
- `kallsyms` shows `msm_gem_dumb_create`, `msm_gem_dumb_map_offset`,
  `drm_mode_create_dumb`, `drm_mode_create_dumb_ioctl` — **dumb buffers are
  supported**. (An earlier note in this repo claiming they were missing came
  from grepping the compressed `prebuilt/kernel`, which carries no symbol-name
  table for those functions; that conclusion was wrong and is retracted.)
- Kernel cmdline pins `msm_drm.dsi_display0=qcom,mdss_dsi_nt36525_truly_video:`
  and `androidboot.dtbo_idx=0`. With overlay 0 the DSI-1 slot is the vendor
  dummy panel and DSI-2 is the EPDC panel, which is exactly what the enabled
  flags above show.

So the real failure was not a missing kernel feature. TWRP's
`find_used_connector_by_type()` returned the **first** connected DSI connector,
i.e. DSI-1 / the dummy panel. Recovery then set a CRTC on the dummy connector
and `disable_non_main_crtcs()` switched off the EPDC CRTC on DSI-2. The visible
panel went dark while the code happily reported `Using drm graphics.`, which
matches the reported "DRM cannot be opened" symptom.

### ROOT CAUSE: recovery DTBO was not embedded in boot.img

`original/1.txt` (dmesg from the failing OrangeFox build) and the 9008 dump
together pin this down exactly:

```
dmesg (failing recovery):
  [1.070522] onyx_epdc_fb_init(): enter!
  [1.071006] onyx_epdc_fb_init(): registered driver end!     <- init only, never probe
  (no 5e00000.qcom,mdss_mdp, no sde-kms, no dsi_ctrl1/phy1)
  cannot find/open a drm device: No such file or directory
  cannot open fb0 (retrying): No such file or directory  (x20, then giving up)

kernel cmdline in that build:
  ... androidboot.dtb_idx=-1347440721 ...        <- 0xafafafaf, garbage
  (no androidboot.dtbo_idx=0 at all)

healthy system cmdline (from the same device, normal boot):
  ... androidboot.dtbo_idx=0 androidboot.dtb_idx=0
```

Measured from the stock 9008 image:

```
stock recovery_a.bin : recovery_dtbo_size = 192929   @ offset 23539712
stock boot_a.bin     : recovery_dtbo_size = 0
the 192929 bytes     : sha256 cb2fdc60...104d52
prebuilt/dtbo.img    : sha256 cb2fdc60...104d52   (byte-identical)
```

Our `recovery.img` had `recovery_dtbo_size = 0`. The qcom bootloader only
applies the DTBO overlay that enables `qcom,mdss_dsi_ctrl1` / `qcom,mdss_dsi_phy1`
and the onyx EPDC panel node when it is embedded in the recovery image — the
`dtbo` partition itself was not found in time
(`partition(s) not found after polling timeout: ... dtbo_a ...`). Without the
overlay `mdss_mdp` never probes, so there is **neither `/dev/dri/card0` nor
`/dev/fb0`**, which is why both the DRM backend and the fbdev fallback failed.

Fix in `BoardConfig.mk`:

```make
BOARD_INCLUDE_RECOVERY_DTBO := true   # -> mkbootimg --recovery_dtbo
```

Rebuilt image now has `recovery_dtbo_size = 192929`, sha256 `cb2fdc60...104d52`,
byte-identical to both stock recovery and `prebuilt/dtbo.img`.

Note the stock recovery also uses a *different kernel* from `boot_a`
(`gd892af341eb5` #418, 2024-08-28 vs `g833f7eb11325` #9, 2025-02-25), but both
kernels contain the same display/EPDC symbol set, so the DTBO was the deciding
factor.

### Waveform file: ramdisk /waveform/ is the one that works

The driver probes several locations. From an actual recovery boot:

```
[4.576274] fail to open /onyxconfig/waveform/waveform.wbf!     <- probe, benign
[4.576296] onyx_epdc_init_wavefw(): request_firmware_nowait [/waveform/eink_waveform.wbf]!
[4.576553] onyx_epdc_fb_fw_handler(): fw->size=256003
[4.508...] o_w_p_p(): waveform file [320_R110_AE4D21_ED060KD1C3_TC]!
[4.597142] mode[0] = 113 frames.  ...  o_w_p_p(): OK!
[4.597637] wait waveform_load_done end.
```

So the effective path is **`/waveform/eink_waveform.wbf` in the ramdisk**,
which the tree already shipped. The 256003-byte table loads and parses
correctly (`frame_rate=85HZ`, 8 waveform modes, `waveform_mode_version=0x19`).

`onyxconfig.bin` (the 32 MiB ext4 partition) contains no `waveform/` directory —
verified by listing the image; it holds only `mmkv/`, `mac_address`,
`ONYX_*_KEY`, `factory_test_config`, `lost+found` and small markers. The
`/onyxconfig/waveform/waveform.wbf` open failure is the driver's first probe
and is expected on this unit.

The earlier attempt to relocate the table to `/vendor/waveform` was therefore
unnecessary. It is harmless to keep the extra copy and the
`/vendor/waveform/` firmware_directory entry, but the load-bearing path is
`/waveform/`.

### Stock recovery kernel vs boot kernel

The 9008 dump shows the stock *recovery* image embeds a different kernel than
the *boot* image:

| image | kernel gz sha256 | version |
| --- | --- | --- |
| `recovery_a.bin` | `13d71616...` | `4.19.157-perf-gd892af341eb5-dirty` #418, 2024-08-28 |
| `boot_a.bin` | `3c45b89e...` | `4.19.157-perf-g833f7eb11325-dirty` #9, 2025-02-25 |
| `prebuilt/kernel` | `3c45b89e...` | same as boot |

Extracting both embedded configs shows only **34 differing options, all USB
networking** (`CONFIG_USB_USBNET` and its sub-drivers). Every display option is
identical. Conclusion: swapping in the stock recovery kernel would gain nothing
for this problem; `prebuilt/kernel` (the boot kernel) is fine to keep.

### Recovery log analysis: DRM opens, screen still frozen

The first build with the embedded DTBO reached DRM successfully:

```
drm: selected connector_id=29 type=16 type_id=1 modes=1
drmModeSetCrtc failed ret=-22          (EINVAL)
Using drm graphics.
drmModePageFlip failed ret=-16         (EBUSY)
```

The kernel side is healthy in that same boot — the DTBO did its job:

```
[1.242737] dsi_phy_driver_probe(): dsi-phy-1 is dummy.
[1.243401] dsi_ctrl_dts_parse(): dsi-ctrl-1 is dummy. has_epdc_panel set true.
[1.243596] dsi_display_parse_boot_display_selection(): ... qcom,mdss_dsi_epdc_cmd
[1.247154] dsi_display_bind: qcom,mdss_dsi_epdc_cmd epdc Panel Type[1]
[1.248171] [drm:_sde_kms_get_splash_data] :2 displays share same splash buf
[1.253413] [drm] Initialized msm_drm 1.3.0 for 5e00000.qcom,mdss_mdp on minor 0
[1.253436] [drm] cont_splash enabled in 1 of 2 display(s)
[1.253442] for dsi-display:1 obj id crtc id = 112 enc id =45
[1.504522] onyx_epdc_fb_probe(): OK!.
[4.576274] fail to open /onyxconfig/waveform/waveform.wbf!
[4.576296] onyx_epdc_init_wavefw(): request_firmware_nowait [/waveform/eink_waveform.wbf]!
[4.576553] onyx_epdc_fb_fw_handler(): fw->size=256003
[4.597142] mode[0] = 113 frames.  ... o_w_p_p(): OK!
[4.597637] wait waveform_load_done end.
```

Waveform loading works from the ramdisk `/waveform/` copy; the
`/onyxconfig/waveform/waveform.wbf` failure is a benign probe first.

The two real defects are in TWRP's DRM backend:

**1. It selected the dummy connector.** The kernel exposes:

| connector | encoder | CRTC | panel |
| --- | --- | --- | --- |
| `[29:DSI-1]` | 28 | 75 | vendor dummy, 1024x758 cmd, `is_dummy=1` |
| `[46:DSI-2]` | 45 | 112 | real EPDC, 301x769 vid, `is_dummy=0` |

Both expose exactly **one** mode, so the earlier "mode variety" ranking was
useless, and the EPDC mode even has the smaller pixel area. `drmModeSetCrtc`
then returns `-22` because the chosen CRTC (75) does not own the EPDC resource.

The reliable signal is which CRTC the vendor left programmed at hand-off:
`cont_splash enabled in 1 of 2 display(s)` proves only CRTC 112 is scanning out.
Selection now scores connectors by *enabled CRTC state*
(`connector_active_state()`), then by encoder presence, then mode area.
Nothing is hardcoded to an index or resolution.

**2. `drm_flip()` returned NULL on page-flip failure.** EPDC is a video-mode
panel forced to connector PRIMARY and rejects `DRM_MODE_PAGE_FLIP` (`-16`
EBUSY). Returning NULL makes TWRP assign `gr_draw = NULL`, so every subsequent
draw is a no-op and the UI freezes even though DRM is "open".

`drm_flip()` now falls back to `drmModeSetCrtc` (which still drives the EPDC
update pipeline) and never returns NULL.

Both live in `patches/0001-minuitwrp-select-real-dsi-connector.patch`, applied
automatically by `build-orangefox.sh`.

### Third run (original/3.log): DRM opens, screen goes white

The build under test was the 19:10 one: it had the SetCrtc fallback but still
the old "first connected connector" pick, so it chose connector 29 again:

```
drm: selected connector_id=29 type=16 type_id=1 modes=1
drmModeSetCrtc failed ret=-22
drmModePageFlip failed ret=-16, falling back to SetCrtc
drmModeSetCrtc fallback failed ret=-22
```

The kernel log shows exactly what that does:

```
[7.449587] create framebuffer: ... (1024x758@XB24) ... stride[4096]   <- dummy geometry!
[7.453773] client_name[crtc75] sde_crtc_enable                        <- dummy CRTC enabled
[7.020935] sde_crtc_prepare_commit_epdc: crtc ... is not is_dummy, dont release fence
[ 4.600303] client_name[crtc112] sde_crtc_enable   <- EPDC was enabled at hand-off
[ 7.020432] client_name[crtc112] sde_crtc_disable  <- and gets switched off
```

So recovery built a 1024x758 framebuffer for the dummy panel, enabled CRTC 75,
and the real EPDC CRTC 112 was left disabled. The panel refreshes (it is no
longer black) but it is scanning out the dummy path, i.e. a blank/white frame.

That is why the screen went from black to uniformly white rather than showing
the UI.

**A mode-area tiebreak cannot fix this.** Measured widths:

| connector | mode | area |
| --- | --- | --- |
| DSI-1 dummy | 1024x758 | 776192 |
| DSI-2 EPDC | 301x769 | 231469 |

The *dummy* has the larger mode, so any "prefer bigger mode" rule picks it.
The scoring therefore now uses only the CRTC-programmed state
(`crtc->mode_valid`, weight 1000) plus encoder presence (10), and deliberately
does **not** compare areas. Ties fall back to the lower `connector_type_id`.

The evidence that `mode_valid` discriminates comes from the trace above: only
CRTC 112 is enabled at hand-off (cont_splash), CRTC 75 is enabled later by
recovery itself. Recovery opens `/dev/dri` before touching any CRTC, so at
selection time only the EPDC CRTC reports a valid programmed mode.

### Fourth run: why the CRTC-state heuristic was also wrong

`original/4.log` was produced by a build that did contain the `crtc->mode_valid`
scoring, yet still selected connector 29 and printed **no** score comparison
line. That combination is the diagnosis: the score line only prints when a later
connector *beats* an earlier one, so 29 won and 46 never outscored it — meaning
**both CRTCs report `mode_valid`** by the time recovery opens `/dev/dri`
(cont_splash programs 112, and the dummy CRTC 75 keeps its previous mode too).
CRTC state therefore does not discriminate on this device.

The vendor driver also marks the *wrong* connector as primary:

```
[drm:_sde_connector_lm_preference] connector[29] disp_type[1]   <- PRIMARY, dummy
sde_connector_init(): connector[29:DSI-1] is dummy panel.
[drm:_sde_connector_lm_preference] connector[46] disp_type[2]   <- SECONDARY, EPDC
_sde_kms_setup_displays(): dsi[1] ... is_primary[0] is_dummy[0]
sde_encoder_get_hw_resources(): epdc panle is SECONDARY dsi, so force set
    hw_res.display_type SDE_CONNECTOR_PRIMARY for sde rm req.
```

So neither DRM primary/secondary flags nor CRTC programming order can be used.

**The stable discriminator is panel geometry.** At DRM level the two connectors
report:

| connector | mode printed to userspace | shape |
| --- | --- | --- |
| 29 (DSI-1 dummy) | 1024x758 | landscape |
| 46 (DSI-2 EPDC) | 301x769 | portrait |

`dsi_display_set_mode: hactive= 301,vactive= 769,fps=90` confirms 301x769 is the
EPDC's native buffer. Selection now scores each candidate as
`(hdisplay < vdisplay ? 1000 : 0) + (900 - area/1024 clamped)`, i.e. prefer a
portrait, small native buffer. Scores: EPDC 1674, dummy 142 — a wide margin that
does not depend on timing.

### Build/runtime traceability (fixed)

The banner prints the build time in **UTC** (`date -u "+%c"` in
`vendor/recovery/OrangeFox_A11.sh`), so a 03:26 UTC+8 build reads as
`19:26:13` in the log. That is correct, not a stale build.

To remove all guesswork the patch now also emits:

```
drm: POKEFIX-drm-select-v3-geometry
drm: candidate id=.. type=.. type_id=.. connected=.. modes=.. [WxH] score=..
```

for **every** connector, before ranking. `POKEFIX-drm-select-v3-geometry` is a
`__attribute__((used))` string, so it is greppable straight from the flashed
ramdisk:

```sh
strings /system/lib64/libminuitwrp.so | grep POKEFIX
```

`build-orangefox.sh` also writes `out/target/product/Poke5S/patch_stamp.txt`
with a hash of the applied patch set.

### Fifth run: correct connector, but SetCrtc still EINVAL — pixel format

`original/5.log` shows the geometry scoring working:

```
drm: POKEFIX-drm-select-v3-geometry
drm: candidate id=29 type=16 type_id=1 connected=1 modes=1 [1024x758] score=142
drm: candidate id=46 type=16 type_id=2 connected=1 modes=1 [301x769] score=1674
drm: connector 46 (301x769) score 1674 beats 29 score=142
drm: selected connector_id=46 ...
```

The UI loads normally (theme, splash, language packs) but every commit fails:

```
drmModeSetCrtc failed ret=-22
drmModePageFlip failed ret=-16, falling back to SetCrtc
drmModeSetCrtc fallback failed ret=-22
```

Compare the framebuffers in the same dmesg:

| created by | mode_cmd | stride |
| --- | --- | --- |
| vendor driver (EPDC splash) | `301x769@AB24` | 1204 |
| TWRP with RGBX_8888 | `301x769@XB24` | 1280 |

`AB24` = `DRM_FORMAT_RGBA8888`, `XB24` = `DRM_FORMAT_XBGR8888`. The kernel is
built with:

```
CONFIG_ONYX_EPDC_DISPLAY_BUF_PIXEL_FORMAT_RGBA=y
# CONFIG_ONYX_EPDC_DISPLAY_BUF_PIXEL_FORMAT_GGGG is not set
```

so the EPDC pipeline only accepts an RGBA-ordered buffer. TWRP's default
`RGBX_8888` allocates `XB24`, and `drmModeSetCrtc` rejects the mismatched
framebuffer with `-22 EINVAL`. This is why the panel went black: the CRTC was
being torn down/re-enabled in a loop with an unusable buffer.

Fix:

```make
TARGET_RECOVERY_PIXEL_FORMAT := ABGR_8888
```

`ABGR_8888` sets `-DRECOVERY_ABGR` in `minuitwrp`, which maps to
`DRM_FORMAT_RGBA8888` (AB24) — the format the vendor splash framebuffer uses.
`ro.minui.pixel_format=ABGR_8888` follows automatically from
`build/make/core/Makefile`.

### Expected result after the pixel-format fix

The vendor's own splash framebuffer and TWRP's framebuffer for the same panel,
taken from one boot:

```
vendor : (301x769@AB24)  pixel_format[875708993] stride[1204]
TWRP   : (301x769@XB24)  pixel_format[875709016] stride[1280]
```

`AB24` = DRM_FORMAT_RGBA8888, `XB24` = DRM_FORMAT_XBGR8888. With
`TARGET_RECOVERY_PIXEL_FORMAT := ABGR_8888` TWRP now allocates the RGBA one,
matching the format the EPDC pipeline is built for.

Check on device after flashing:

```sh
# must print POKEFIX-drm-select-v3-geometry (proves this build is running)
strings /system/lib64/libminuitwrp.so | grep POKEFIX
getprop ro.minui.pixel_format          # expect ABGR_8888
```

and in `/tmp/recovery.log`:

```
drm: selected connector_id=46 ...
setting DRM_FORMAT_RGBA8888 and GGL_PIXEL_FORMAT_RGBA_8888
```

In dmesg the framebuffer should now be created as `(301x769@AB24)`, and the
`drmModeSetCrtc failed ret=-22` lines must disappear.

### Sixth run (dmesg1.log): commit always times out — EPDC needs a waveform-backed framebuffer

With the geometry selection and RGBA format both in place the connector is
correct and the CRTC is enabled, yet nothing appears:

```
[7.440871] mdss_mdp_epdc_open: caller[msm_drm_open+...] task[recovery]
[7.443623] client_name[crtc112] sde_crtc_enable
[7.443665] dsi_display_set_mode: hactive=301, vactive=769, fps=90
[7.446932] dsi_panel_tx_cmd_set: panel ... dsi_panel_enable
[7.552075] [drm:sde_kms_wait_for_commit_done:1282] [sde error]wait for commit done returned -110
[7.552075...] (repeats 151 times across the session)
[12.544095] mdss_mdp_epdc_thread_wait_exit: wait frame_done_complete timeout!
[12.840074] sde_encoder_phys_vid_single_vblank_wait(): vid_wait_for_vblank fail.
                                                             resume_kickoff_cnt[0]
```

`-110` is **ETIMEDOUT**, not EINVAL. Every commit times out and the kickoff
counter stays at 0, so nothing is ever scanned out — the panel goes black after
one refresh attempt.

The decisive difference is in how the framebuffer is created:

```
# driver-created (works)
[1.499537] create framebuffer ... (301x769@AB24) ... 
[1.499537] msm_framebuffer_create_waveform(): allocating waveform framebuffer
           933888 bytes for fb 0. fb obj id[121] wf_fb[...] drm_fb[...] iova[0xfff00000]
[4.598462] mdss_mdp_epdc_send_null_frame: send out null frame!!!

# TWRP-created (commit never completes)
[2.436688] create framebuffer ... (301x769@RA24) ... stride[1280]
[7.640911] create framebuffer ... (301x769@RA24) ... stride[1280]
           ^ no msm_framebuffer_create_waveform() line
```

On this kernel an EPDC scanout buffer must carry an attached **waveform
framebuffer** (`wf_fb`, allocated by `msm_framebuffer_create_waveform`, with its
own IOVA) plus the EPDC null-frame handshake. A plain `drmModeAddFB2` dumb
buffer — which is all `minuitwrp/graphics_drm.cpp` creates — has no waveform
attachment, so the EPDC pipeline has nothing to drive and the commit never
signals completion.

This also explains the earlier, confusing progression:

| symptom | why |
| --- | --- |
| no `/dev/dri` at all | recovery DTBO not embedded |
| white screen | dummy connector selected (1024x758) |
| black + frozen | correct connector, but plain fb has no waveform backing |

### The hard constraint: no fbdev node, and no userspace waveform ioctl

Two facts close off the simple routes:

1. **No fbdev node is ever registered.** The kernel contains
   `register_framebuffer`, and `onyx_epdc_fb_probe()` even allocates its own
   8bpp shadow buffer and runs `mdp_fb_info_init`, but `register_framebuffer` is
   never called at runtime:

   ```
   [1.487758] onyx_epdc_fb_probe(): videomemory=... screen_size=0xBD800h,
              dpyw=1024, dpyh=758, pixel bits=8 bits
   [1.487763] info->fix.smem_len=be000
   [1.254680] mdp_fb_info_init:
   # ...no register_framebuffer(), and /dev/fb* never appears
   ```

   `CONFIG_FB_MSM_MDSS_EPDC_PANEL_PERF=y` (the PERF variant) takes the
   DRM-only path; the non-PERF `CONFIG_FB_MSM_MDSS_EPDC_PANEL` is `not set`.
   So fbdev is not a fallback on this unit — the kernel was not built to
   expose one.

2. **There is no userspace ioctl to attach a waveform framebuffer.**
   `msm_framebuffer_create_waveform()` exists only as an internal kernel
   symbol. Searching the kernel image for `CREATE_WAVEFORM`, `WAVEFORM_IOCTL`,
   `EPDC_IOCTL` or any `DRM_IOCTL_MSM` yields nothing. Userspace cannot ask
   DRM for a waveform-backed buffer, which is precisely the buffer the EPDC
   commit path requires.

Both of these mean the recovery UI cannot reach the panel through plain DRM,
no matter which connector, pixel format, or flag is chosen.

### Measured summary of every attempt

| build | symptom | cause found |
| --- | --- | --- |
| no embedded DTBO | no `/dev/dri` | overlay absent, `mdss_mdp` never probed |
| first connector wins | white screen | dummy DSI-1 (1024x758) selected |
| CRTC-state scoring | still white | both CRTCs report `mode_valid` |
| geometry + RGBX | black, frozen | `XB24` buffer rejected |
| geometry + ABGR | black, one refresh | commit `-110` timeout: plain fb has no waveform backing |

`wait for commit done returned -110` occurred **151 times** in one boot
session. The cause is identified in the next section (wrong CRTC), not a missing
waveform buffer.

### Superseded: this turned out not to be a waveform-buffer wall

An earlier reading of the logs concluded that the EPDC needs a waveform-backed
framebuffer that userspace cannot create. That conclusion was based on the
`-110` timeouts, but the seventh run showed the actual cause was simply the
wrong CRTC being driven (connector 46 mapped onto the dummy CRTC 75). See the
next section; the plain dumb buffer is fine once the CRTC is right.

### SEVENTH run: the real bug was CRTC selection, not the framebuffer

`dmesg2.log` at the first recovery start shows the connector was chosen
correctly yet the *wrong CRTC* was driven:

```
[7.441381] client_name[crtc75] sde_crtc_enable        <- dummy panel CRTC!
[7.441417] dsi_display_set_mode: hactive=301 vactive=769
[7.443489] dsi_clk ... is_cont_splash_enabled[0]
[7.592104] sde_kms_wait_for_commit_done: -110
```

Connector 46 (EPDC) was mapped onto **CRTC 75**, which belongs to the dummy
DSI-1 encoder. Feeding the EPDC 301x769 mode to the dummy CRTC can never
complete a commit, so `-110` (ETIMEDOUT) repeats until recovery aborts.

Root cause in `find_crtc_for_connector()`:

```c
crtc = -1;
for (i = 0; i < connector->count_encoders; i++) {
    encoder = drmModeGetEncoder(fd, connector->encoders[i]);
    for (j = 0; j < resources->count_crtcs; j++) {
        if (!(encoder->possible_crtcs & (1 << j)))
            continue;
        crtc = resources->crtcs[j];      // <-- first possible CRTC, never checked
        break;
    }
```

Both DSI connectors advertise the **same** `possible_crtcs`, and connector 46
has `encoder_id == 0` (the vendor binds the EPDC encoder lazily), so the loop
always returns the first CRTC — 75, the dummy one.

Fix: when the connector has no bound encoder, scan `possible_crtcs` and prefer a
CRTC that is already programmed with the connector's own mode
(`mode_valid && mode == connector->modes[0]`). Only if none matches does it fall
back to the first possible CRTC (upstream behaviour).

Measured CRTC/mode pairing on this unit:

| connector | mode | correct CRTC | wrong CRTC |
| --- | --- | --- | --- |
| 29 DSI-1 dummy | 1024x758 | 75 | 112 |
| 46 DSI-2 EPDC | 301x769 | 112 | 75 |

### What the kernel driver actually is

Disassembling the kernel image (`objdump -D -b binary -m aarch64`) around
`onyx_epdc_fb_probe` (file offset `0x5437b0`) confirmed:

- The EBC control interface is a **char-device ioctl set numbered `0x7000` /
  `0x7001`** (seen as `mov w0, #0x7000` / `#0x7001` next to the
  `GET_EBC_BUFFER` / `SET_EBC_BUFFER` log strings at `0x540ccc`, `0x540df8`).
  These are vendor numbers, not `_IOW`-encoded.
- Helpers `0x551598`, `0x551528`, `0x5516f8` implement buffer lookup/allocation
  for that ioctl path.
- `register_framebuffer()` fails on this configuration, which is why the probe
  prints `fb-1: onyx_epdc frame buffer` — the negative index is the error
  return. There is no usable fbdev node.

That ioctl path exists but is only reachable through the driver's own char
device; it is not needed once the CRTC mapping is correct.

### EIGHTH run: why the CRTC fix must not rely on mode_valid

Tracing `crtc112` / `crtc75` through `dmesg2.log`:

```
[ 4.599977] client_name[crtc112] sde_crtc_enable     <- kernel cont_splash
[ 5.138638] msm_lastclose: begin.                    <- TWRP pre-UI stage exits
[ 5.165792] client_name[crtc112] sde_crtc_disable     <- 112 torn down
[ 7.441381] client_name[crtc75]  sde_crtc_enable      <- 2nd recovery stage, wrong CRTC
[12.729610] client_name[crtc75]  sde_crtc_disable
[12.823744] client_name[crtc75]  sde_crtc_enable      <- abort loop every 5.3s
```

`msm_drm_open`/`mdpr_epdc_release` report `task[recovery]` for both the 4.598s
null frame and the 5.13s teardown, so a single recovery stage opens DRM, the
vendor null frame stalls, and the stage exits — and `msm_lastclose` then disables
CRTC 112. By the time the UI stage opens DRM, **112 no longer carries a valid
mode**, so a "prefer the CRTC whose mode matches" rule degrades to the fallback
and picks 75 again.

That is why v5 orders its decision differently and, crucially, **logs the data
needed to settle it** instead of guessing:

1. the CRTC the connector is already bound to (`encoder->crtc_id`),
2. a possible CRTC whose `mode_valid` mode matches the connector's mode,
3. otherwise the first possible CRTC (upstream).

Every candidate is printed with its real state:

```
drm: POKEFIX-drm-select-v5
drm: candidate id=46 ... [301x769] score=1674
drm: connector 46 possible crtc 75 (mode_valid=?, ...)
drm: connector 46 possible crtc 112 (mode_valid=?, ...)
drm: connector 46 -> crtc ??? (mode matches 301x769 | fallback)
```

Which of these lines appears decides the next step:

- `112 ... mode matches` -> CRTC mapping solved; if the panel still does not
  update, the remaining issue is the vendor null-frame stall.
- `75 ...` only, with `112 (mode_valid=0, no mode)` -> CRTC 112 was torn down by
  lastclose. The fix is then to keep the DRM fd alive across TWRP's two stages so
  `msm_lastclose` never runs before the UI opens the device.

### NINTH run: plane attachment is the only reliable CRTC signal

`dmesg2.log` at **2.43s** — TWRP's very first DRM open — shows the sequence that
explains everything:

```
[2.434271] mdss_mdp_epdc_open: caller[msm_drm_open+...] task[recovery]
[2.437361] create framebuffer: ... (301x769@RA24) ...     <- EPDC geometry, already correct
[2.438314] sde_encoder_get_hw_resources(): epdc panle is SECONDARY dsi, so force set
           hw_res.display_type SDE_CONNECTOR_PRIMARY for sde rm req.
[2.438323] _sde_rm_reserve_lms(): req number of lm: 1
[2.438362] [drm:_sde_plane_validate_shared_crtc:2697] [sde error]
           plane49 pipe:1 used in cont-splash on crtc:112
```

So the connector and framebuffer were right from the start; the failure is
**resource reservation**: plane 49 is still held by the kernel's cont-splash on
**CRTC 112**, and when TWRP asks SDE to reserve it for its own commit, the
request is denied. Every commit then times out (`-110`) and recovery aborts.

This also explains why the previous two heuristics could not work:

- CRTC `mode_valid` is cleared by `msm_lastclose` between TWRP's two stages,
- both DSI connectors advertise identical `possible_crtcs`,
- the vendor forces `SDE_CONNECTOR_PRIMARY` for the EPDC, so display-type flags
  are inverted relative to reality.

**What does distinguish 112 from the dummy's 75 is which planes are attached.**
`plane49` is attached to CRTC 112 at cont-splash time and to nobody after. So
selection now reads the plane table (`drmModeGetPlaneResources` /
`drmModeGetPlane`) and prefers, in order:

1. the CRTC the connector is already bound to,
2. **the possible CRTC with the most attached planes** (the splash CRTC),
3. a possible CRTC whose mode matches the connector's mode,
4. the first possible CRTC (upstream behaviour).

Every step is logged:

```
drm: POKEFIX-drm-select-v6
drm: candidate id=29 ... [1024x758] score=142
drm: candidate id=46 ... [301x769] score=1674
drm: connector 46 possible crtc 75  (mode_valid=?, planes=0)
drm: connector 46 possible crtc 112 (mode_valid=?, planes=1)
drm: connector 46 -> crtc 112 (splash planes=1)
```

### TENTH run: the fix is to release the main CRTC, not to pick a different one

The 2.43s trace (TWRP's FIRST DRM open, while cont-splash is still alive) stops
before any CRTC enable:

```
[2.437361] create framebuffer: ... (301x769@RA24) ...      <- right panel, right format
[2.438314] sde_encoder_get_hw_resources(): ... SDE_CONNECTOR_PRIMARY
[2.438362] [drm:_sde_plane_validate_shared_crtc:2697] [sde error]
           plane49 pipe:1 used in cont-splash on crtc:112
   (no sde_crtc_enable, no dsi_display_set_mode, no commit)
```

No `sde_crtc_enable` line means the request never got past SDE resource
validation. And the driver documents exactly which plane that is:

```
[drm:_sde_kms_drm_obj_init] drm epdc resource -- obj id plane[49][plane-0]
    crtc[112][crtc-1] connect[46][DSI-2] encoder[45][DSI-45]
```

`plane49` **is** the EPDC CRTC's primary plane, and cont-splash is holding it.
Any attempt to drive CRTC 112 while that reservation exists is rejected, so
choosing a different CRTC (75) only moves the failure to a -110 timeout.

`disable_non_main_crtcs()` tears down **other** CRTCs only, so the splash
reservation on the main CRTC survives forever. v7 therefore releases the main
CRTC first:

```c
printf("drm: releasing splash on crtc %u before enabling\n", ...);
drm_disable_crtc(drm_fd, main_monitor_crtc);   /* SetCrtc fb=0, connectors=NULL */
```

`drm_disable_crtc()` issues `drmModeSetCrtc(crtc, 0, 0, 0, NULL, 0, NULL)`,
the standard "empty" commit that clears every plane attached to that CRTC and
drops the cont-splash reservation. Only then is the CRTC re-enabled with our own
framebuffer.

Expected device log after flashing v7:

```
drm: POKEFIX-drm-select-v7
drm: connector 46 possible crtc 112 (mode_valid=?, planes=1)
drm: connector 46 -> crtc 112 (splash planes=1)
drm: releasing splash on crtc 112 before enabling
```

and dmesg should show `sde_crtc_enable` for crtc112 with **no**
`_sde_plane_validate_shared_crtc ... used in cont-splash` error.

### v8: the release step is now verified, not assumed

`drm_disable_crtc()` issues `drmModeSetCrtc(crtc, fb=0, connectors=NULL,
mode=NULL)`, the standard empty commit that clears the CRTC's planes. But the
same SDE plane validation that rejects our normal commit could also reject this
one, so v8 turns enable/disable into status-returning calls and logs what
actually happened:

```
drm: POKEFIX-drm-select-v8
drm: connector 46 -> crtc 112 (splash planes=1)
drm: releasing splash on crtc 112 before enabling
drm: splash release on crtc 112 returned 0            <- empty commit accepted
drm: initial SetCrtc on crtc 112 returned 0           <- our framebuffer accepted
```

Both values matter:

| release | initial SetCrtc | meaning |
| --- | --- | --- |
| 0 | 0 | splash released, our fb scanning out — done |
| 0 | -22 | release worked but the fb was rejected (format/mode) |
| -22 | any | SDE refuses the empty commit too; plane49 must be bypassed |

In the third case the remaining option is to skip `drmModeSetCrtc` and bind a
different plane explicitly with `drmModeSetPlane`: the driver advertises four
planes and only `plane49` is the splash-held one.

```
[drm:_sde_kms_drm_obj_init] create drm_plane, pipe[1] obj id[49] primary_plane[1]
                           create drm_plane, pipe[9] obj id[65] primary_plane[1]
                           create drm_plane, pipe[9] obj id[68] primary_plane[0]
                           create drm_plane, pipe[1] obj id[72] primary_plane[0]
```

`plane65` (pipe 9) is a primary plane that is NOT the EPDC splash plane, so it
can carry our framebuffer on CRTC 112 without touching plane49. That path is
prepared but only worth enabling once the log confirms `release returned -22`.

### v9: the CRTC choice must survive TWRP's stages

The plane-based signal only exists during the **first** recovery stage, while the
kernel cont-splash is alive. That stage then exits, `msm_lastclose` tears the
splash down, and by the next stage every CRTC reports `planes=0` and
`mode_valid=0`. Re-running the same heuristic would fall back to the dummy CRTC
again — the earlier nine attempts each died on exactly this.

v9 therefore caches the decision:

```c
#define POKEFIX_CRTC_CACHE "/tmp/pokefix_crtc_id"
```

`find_crtc_for_connector()` first tries the cached id, re-validating it against
the live CRTC list and against the connector's `possible_crtcs`, so a stale id
can never select something invalid. Only if that fails does it fall back to the
plane / mode / first-possible heuristics, and whichever wins is written back.

Log sequence on device:

```
drm: POKEFIX-drm-select-v9
drm: connector 46 -> crtc 112 (splash planes=1)
drm: cached crtc 112 in /tmp/pokefix_crtc_id
...
(second stage)
drm: connector 46 -> crtc 112 (cached)
```

`/tmp` is tmpfs inside the recovery ramdisk, so the file survives the stage
exec. If it cannot be written the code logs
`could not cache crtc <id> (<errno>)` and silently degrades to the heuristics.

### v10: ground truth from the stock vendor partition

The 9008 dump's `super.bin` was parsed (LP v10 metadata, partition table at
offset `0x3100`, 52-byte entries, extents in **512-byte** sectors) and the real
`vendor_a` partition was extracted (490 MiB ext4, UUID 11b98124-...). It
answers several open questions with vendor authority instead of inference.

**Backlight.** `vendor/etc/init/hw/init.onyx.rc` drives the frontlight LEDs
directly:

```
chmod 0666 /sys/class/backlight/onyx_bl_br/brightness
chmod 0666 /sys/class/backlight/onyx_bl_ct/brightness
```

`panel0-backlight` / `panel1-backlight` are the msm-drm per-connector nodes and do
**not** appear in the stock init at all. Recovery now writes all three (panel1,
onyx_bl_br, onyx_bl_ct); missing nodes fail silently.

**Display orientation.** `vendor/build.prop` carries

```
ro.surface_flinger.primary_display_orientation=ORIENTATION_270
vendor.display.lcd_density=212
```

which matches the kernel's `onyx_epdc_parse_dt(): ... sf_rotation[270]`. The
panel therefore exposes a single DRM mode of 301x769 while the *logical* screen
is 758x1024 (rotation applied by the driver/EPDC, not by userspace). TWRP has no
rotation support, so rendering at the DRM mode size 301x769 is the correct
approach — the driver rotates. `OF_SCREEN_W/H` stay at 758x1024 for layout math.

**The stock display path is plain DRM.** `vendor/bin/init.qti.display_boot.sh`
and the composer service only set generic QTI properties; there is no
EPDC-specific userspace handshake beyond the kernel driver. SurfaceFlinger drives
the panel through normal `/dev/dri`, which confirms the approach used here.

**Probe reliability.** The node-capture script had been registered under `on
init`, which fires before the ramdisk `/system` is in place, so it never ran. It
is now hooked to `on fs`, after `wait /dev/block/platform/soc/${bootdevice}`.

### v11: two-phase probing so one pull answers everything

The probe script had two problems: it was hooked to `on init` (which fires before
the ramdisk `/system` exists, so it never ran), and even when it runs it only
captures the pre-DRM state.

`system/etc/init/hw/init.rc` does fire `on fs` in recovery — `on late-init`
explicitly does `trigger fs`, and adbd's functionfs mount lives in that block,
which is why adb works. So the early probe is now attached to `on fs`, after
`wait /dev/block/platform/soc/${ro.boot.bootdevice}`.

The graphics backend additionally runs a **late** probe right after its first
`SetCrtc`, so the two files bracket the decision:

```
/tmp/poke5s-probe.log        <- before TWRP opened /dev/dri
/tmp/poke5s-probe-late.log   <- after the backend settled on a CRTC
```

The script now takes an output path argument and records, for both phases:

- `/dev` entries matching epdc/ebc/onyx/fb/dri, plus `/dev/onyx`
- `/sys/class/misc`, `/sys/class/graphics`, `/sys/class/drm`
- `/proc/devices` and `/proc/misc` (char-device registration)
- every connector's `status` / `enabled` / `modes`
- every backlight node with brightness and maximum
- the cached CRTC id (`/tmp/pokefix_crtc_id`)
- `ro.boot.dtbo_idx`, `ro.boot.dtb_idx`, `ro.minui.pixel_format`,
  `ro.surface_flinger.primary_display_orientation`, `ro.crypto.state`

Pull both with:

```sh
adb pull /tmp/poke5s-probe.log
adb pull /tmp/poke5s-probe-late.log
```

### v12: /data cannot mount — the encryption path never engages

Separate from the display work, recovery cannot mount `/data`:

```
I:Can't probe device /dev/block/mmcblk0p77
I:Unable to mount '/data'
I:Actual block device: '/dev/block/mmcblk0p77', current file system: 'f2fs'
```

Partition numbering was verified against the 9008 GPT dump:

| partition | number | state in recovery |
| --- | --- | --- |
| `persist` | p40 | mounts (ext4) |
| `metadata` | p41 | **mounts** (ext4, `discard`) |
| `userdata` | p77 | F2FS magic mismatch |

The kernel reports

```
F2FS-fs (mmcblk0p77): Magic Mismatch, valid(0xf2f52010) - read(0x275397b4)
```

so `userdata` is not plain F2FS — it is the metadata-encrypted (dm-default-key)
volume, which is expected for FBEv2. Recovery parses the crypto options
correctly:

```
I:FBE contents 'aes-256-xts', filenames 'aes-256-cts:v2+emmc_optimized+wrappedkey_v0'
I:Metadata contents 'aes-256-xts', filenames 'wrappedkey_v0'
I:setting Key_Directory to: /metadata/vold/metadata_encryption
```

and `-DUSE_FSCRYPT` is on, so `fscrypt_mount_metadata_encrypted()` is compiled in.
The gap is the trigger: `TWPartitionManager::Decrypt_Device()` only runs when
`Decrypt_Data->Is_Encrypted` is set, and `TWPartition::Setup_Data_Partition()`
sets it inside `if (Is_Present)` after `Mount(false)` fails. Since recovery prints
`Can't probe device` first, the probe failure path is taken instead.

A diagnostic line was added there so one boot tells us which path ran:

```
POKEFIX: /data mount failed; Is_Present=1 Key_Directory='/metadata/vold/metadata_encryption'
```

The probe script also now records the encryption state directly: the first 64
bytes of `userdata`, whether `/metadata/vold/metadata_encryption` exists, and the
`/dev/block/dm-*` node list.

### v13: the metadata-decrypt chain, traced end to end

The FBEv2 path is fully wired in this tree, so the question was only *which
branch actually runs*. Reading the code in order:

```
TWPartitionManager::Process_Fstab()
  └─ DataManager::SetValue(TW_IS_ENCRYPTED, 1);
     Decrypt_Data();                                  // partitionmanager.cpp:381
        └─ if (Decrypt_Data->Is_Encrypted && !Is_Decrypted)
              └─ fscrypt_mount_metadata_encrypted(...) // needs -DUSE_FSCRYPT
```

`-DUSE_FSCRYPT` and `-DTW_INCLUDE_FBE_METADATA_DECRYPT` are both set
(`Android.mk:325`), so the decrypt call is compiled in. `Key_Directory` is
correctly parsed — the log shows `setting Key_Directory to:
/metadata/vold/metadata_encryption` **before** `Can't probe device
/dev/block/mmcblk0p77`, so the ordering is not the problem.

The remaining suspect was `TWPartition::Setup_Data_Partition()`. Its
`Is_Present == false` branch had a hole:

```c
} else if (Key_Directory.empty()) {
    LOGERR("Primary block device ... is not present!");
}   // <- nothing happens when Key_Directory is NOT empty
```

If the block device is not resolvable at that moment (which is the case for a
metadata-wrapped volume that blkid cannot read), `Is_Encrypted` was never set,
so `Decrypt_Data()`'s guard failed silently and nothing was ever reported.

Fixed — that branch now marks the partition encrypted so the metadata-decrypt
path runs instead of being skipped, and four diagnostic lines were added so a
single boot identifies the exact branch:

```
POKEFIX: /data mount failed; Is_Present=1 Key_Directory='/metadata/vold/...'
POKEFIX: /data not present yet but Key_Directory='...'; marking encrypted
POKEFIX: Decrypt_Data entry: found=1 encrypted=? decrypted=? keydir='...'
POKEFIX: calling fscrypt_mount_metadata_encrypted(dev='...', mnt='/data')
```

Reading them tells us directly:

| observed | meaning |
| --- | --- |
| `marking encrypted` then `Decrypt_Data entry: encrypted=1` | the hole is fixed and decrypt runs |
| only `mount failed` and no `Decrypt_Data` line | `Process_Fstab` bailed before the crypto block |
| `calling fscrypt_...` but no success line | `fscrypt_mount_metadata_encrypted()` itself fails |

### v14: the real decrypt blocker is a chicken-and-egg on ro.crypto.state

Tracing the vendor crypto services on the device log made the failure explicit —
none of them ever start:

```
grep -E 'init.svc.(qseecomd|keymaster)' recovery2.log   -> no match
grep -E '^crypto.ready'                 recovery2.log   -> no match
grep -E '^sys.listeners.registered'     recovery2.log   -> no match
```

The startup chain in `init.recovery.qcom_decrypt.rc` is:

```
on property:ro.crypto.state=encrypted && property:ro.boot.dynamic_partitions=true
    start prepdecrypt                       # sets crypto.ready=1 (prepdecrypt.sh:109)

on property:crypto.ready=1 && property:hwservicemanager.ready=true
    start qseecomd                          # needs /dev/qseecom, provided on fs

on property:sys.listeners.registered=true
    start keymaster-4-1-qti
```

`hwservicemanager.ready=true` *is* set (verified in the log), and the binaries,
`/dev/qseecom` rule and `prepdecrypt.sh` are all present in the ramdisk. The only
missing link is the very first condition: **`ro.crypto.state` was never set**.

That property is only published by `TWPartitionManager::Set_Crypto_State()`
(`partitionmanager.cpp:150`), which runs from `Decrypt_Data()` — and
`Decrypt_Data()` itself needs `Is_Encrypted`, which requires the fstab to have
been parsed with a `keydirectory=`. So:

```
fstab has keydirectory=  ->  Is_Encrypted (v13 fix)
   -> Set_Crypto_State() -> ro.crypto.state=encrypted
      -> prepdecrypt -> crypto.ready=1
         -> qseecomd -> keymaster
            -> read_key() can work
```

but `Decrypt_Data()` is called *after* the services are supposed to be up, so on
a cold boot the ordering was circular and nothing ran.

Fixed by publishing the property as soon as the fstab shows a `keydirectory=` on
`/data`, i.e. in `Setup_Data_Partition()` before any decrypt attempt:

```c
if (!Key_Directory.empty()) {
    property_get("ro.crypto.state", crypto_state, "error");
    if (strcmp(crypto_state, "error") == 0) {
        property_set("ro.crypto.state", "encrypted");
    }
}
```

Diagnostics added (all four verified present in the ramdisk):

```
POKEFIX: set ro.crypto.state=encrypted from Key_Directory='...'
POKEFIX: /data mount failed; Is_Present=1 Key_Directory='...'
POKEFIX: crypto.state='...' crypto.type='...' crypto.ready='...'
POKEFIX: Decrypt_Data entry: found=? encrypted=? decrypted=? keydir='...'
POKEFIX: calling fscrypt_mount_metadata_encrypted(dev='...', mnt='/data')
```

Expected on the next boot: `set ro.crypto.state=encrypted`, then
`init.svc.qseecomd=running` and `init.svc.keymaster-4-1-qti=running` in the
property dump, then `calling fscrypt_mount_metadata_encrypted`, then either
`Successfully decrypted metadata encrypted data partition` or
`Unable to decrypt metadata encryption`.

### v15: ro.crypto.type is the second half of the same deadlock

Setting `ro.crypto.state` alone was not enough. `prepdecrypt.sh` checks the
type before doing anything:

```sh
check_encrypt()
{
	encrypt_type=$(getprop ro.crypto.type)
	if [ "$encrypt_type" = "file" ]; then
		log_print 1 "File Based Encryption (FBE) is present."
	elif [ "$encrypt_type" = "block" ]; then
		log_print 1 "Full Device Encryption (FDE) found."
	else
		log_print 0 "Unknown decryption type or type not set. Exiting script."
		exit 1        # <- crypto.ready is never set
	fi
}
```

On exit path 1 the script never reaches

```sh
setprop crypto.ready 1        # prepdecrypt.sh:109 / :133
```

so `qseecomd` still would not start even with `ro.crypto.state=encrypted`.

Both properties are consequently published together, straight from the fstab
evidence:

```c
if (!Key_Directory.empty()) {
    /* keydirectory= means the volume is metadata-encrypted */
    if (ro.crypto.state unset) property_set("ro.crypto.state", "encrypted");
    if (ro.crypto.type  unset) property_set("ro.crypto.type",  "file");
}
```

The rest of `prepdecrypt.sh`'s prerequisites were verified present in the
ramdisk:

| requirement | state |
| --- | --- |
| `#!/sbin/sh` | `/sbin/sh -> /system/bin/sh` symlink exists |
| `ro.build.version.sdk` | `30` (`prop.default`) |
| `ro.build.ab_update` | `true` |
| `ro.boot.slot_suffix` | `_a`, so `recpath=/dev/block/.../recovery_a` |
| `recovery_a` partition | present in the 9008 GPT dump |

With `recovery_a` existing, `prepdecrypt` takes `SETPATCH=false`, which is the
correct path for a device that has a real recovery partition.

### Complete decode of the onyx EPDC ioctl interface

Systematic function-boundary reconstruction of the kernel image (33,023 ARM64
prologues harvested, then matched against the display string cluster) shows that
**the entire EBC control path is one 15,352-byte dispatch function**:

```
epdc_ioctl       0x53f4f8 .. 0x5430f0     (next function 0x5430f0)
```

That single function contains the `GET_EBC_BUFFER`, `SET_EBC_SEND_UPDATE`,
capture, LUT and wait-all-update cases that earlier appeared to be separate
routines.

**Dispatch mechanism** (disassembled at `0x53f550`):

```
53f57c: sub  w8, w1, #0x7, lsl #12      w8 = cmd - 0x7000
53f580: cmp  w8, #0x11d                 valid 0 .. 0x11D  (286 commands)
53f58c: b.hi default                    out of range -> -EINVAL
53f590: adrp x9, 0x1621000 ; #0x858     jump table @ 0x1621858
53f59c: ldrh w11, [x9, x8, lsl #1]      16-bit relative offsets
53f5a0: add  x10, x10, w11, lsl #2      target = 0x53f5a8 + off*4
53f5a4: br   x10
```

Two further commands (`0x7210`, `0x7211`) are handled by an explicit
`cmp`/`b.eq` pair before the table, and everything else falls to the default
handler at `0x5430b4`, which returns `-EINVAL` and restores the stack canary.

**Decoded command table** (handler addresses are the jump targets):

| cmd | handler | function (from the driver's own log strings) |
| --- | --- | --- |
| `0x7000` | `0x540cbc` | `GET_EBC_BUFFER` |
| `0x7001` | `0x540d3c` | `SET_EBC_SEND_BUFFER` |
| `0x7002` | `0x540edc` | `GET_EBC_DRIVER_SN` |
| `0x7003` | `0x540f54` | `GET_EBC_BUFFER_INFO` |
| `0x7004` | `0x54100c` | `SET_EBC_LUT_ENABLE` |
| `0x7005` | `0x5430b4` | default (unused slot) |
| `0x7006`–`0x7027` | `0x53f5a8`..`0x540404` | per-command `copy_from_user` + field update |
| `0x700F` | `0x541028` | `SET_EBC_CLEAR_ALL_UPDATE` |
| `0x7010` | `0x5410a8` | `SET_EBC_WAIT_ALL_UPDATE_COMPLETE` |
| `0x7013` | `0x5410e8` | capture from `epd_buffer` |
| `0x7016` | `0x541188` | `SET_EBC_CAPTURE_STOP` |
| `0x701B` | `0x5411cc` | `SET_EBC_CAPTURE_STOP` (variant) |
| `0x7028`–`0x7117` | `0x5430b4` | 240 unassigned slots -> `-EINVAL` |
| `0x7118`–`0x711D` | `0x540474`..`0x5406e4` | additional update/capture ops |
| `0x7210`,`0x7211` | `0x540768`, `0x53f654` | two extra ops outside the table |

There are **46 distinct handlers**. The `(no string)` entries are the plain
parameter setters: each begins with `bl 0x11f6d58`
(`__arch_copy_from_user`) and then writes one field, which is why they carry no
log message.

**Conclusion for the display port:** the interface is real and complete, but it
is only reachable through the driver's own `file_operations`. The probe routine
(`onyx_epdc_fb_probe`, `0x543768`) never calls `misc_register`,
`register_chrdev` or `device_create`, and `register_framebuffer` leaves the fb
index at `-1`, so neither a `/dev/onyx_epdc*` node nor a `/dev/fb*` node is
created. Userspace therefore cannot use `0x7000`-style commands on this unit.
The only supported userspace path is DRM, which is what the TWRP patch targets.

### Display stack: what is fully resolved, and what remains unknown

Resolved with evidence (see the ioctl section above and the earlier kernel
sections):

1. **Userspace interface surface** — the EPDC control path is one 15,352-byte
   dispatch function at `0x53f4f8`, driven by a 16-bit jump table at
   `0x1621858`, covering commands `0x7000`-`0x711D` plus `0x7210`/`0x7211`.
   46 distinct handlers were enumerated and the five logged ones mapped to
   their exact command numbers.
2. **Node exposure** — no `misc_register` / `register_chrdev` / `device_create`
   call exists in `onyx_epdc_fb_probe` (`0x543768`), and `register_framebuffer`
   leaves the fb index negative, so there is neither a `/dev/onyx_epdc*` node
   nor a `/dev/fb*` node. This is why the fbdev fallback cannot work and why the
   `0x7000` commands are unreachable from TWRP.
3. **DRM topology** — two connected DSI connectors; `29:DSI-1` is a 1024x758
   dummy with encoder 28 / CRTC 75, `46:DSI-2` is the real 301x769 EPDC with
   encoder 45 / CRTC 112. The driver forces `SDE_CONNECTOR_PRIMARY` for the EPDC
   resource request, which is why display-type flags are inverted.
4. **Splash interaction** — `plane49` is the EPDC CRTC's primary plane and
   cont-splash holds it, producing
   `used in cont-splash on crtc:112` for any competing commit.
5. **Pixel format** — the vendor's own EPDC framebuffer is `AB24`
   (`DRM_FORMAT_ABGR8888`), set by `CONFIG_ONYX_EPDC_DISPLAY_BUF_PIXEL_FORMAT_RGBA`.

Still unknown, and why further static work does not help: the DRM callback
strings (`wait for commit done`, `used in cont-splash`, the `[drm:%s:%d]`
source-file markers) are not reachable by `adrp/add` or by 64-bit pointer
scans in this image. They are consumed through `printk` metadata
(`__bug_table`-style entries) or per-module data that a raw `Image` does not
expose. Locating them requires a linked `vmlinux` with symbols, not the
compressed kernel from the boot partition.

For the port itself this does not block progress: every decision the TWRP
backend needs (which connector, which CRTC, which format, whether to release the
splash reservation) is now determined from measured device state rather than
from kernel internals.

### Complete display-stack symbol recovery from the raw kernel Image

The earlier conclusion that the camera could not be resolved further was wrong.
The compressed kallsyms tables are indeed not reachable through `adrp/add` or
64-bit pointer scans, but the compiler emits **one `__func__` literal per
function into `.rodata`, in source order**, and those literals are plain
printable NUL-terminated strings. Scanning them recovers every display function
name with its address (`tools/epdc-funcmap.py`).

**EPDC panel driver (`drivers/.../onyx_epdc_fb`) — 59 functions, complete:**

```
onyx_epdc_fb_init / _exit / _probe / _remove / _suspend / _resume / _blank
onyx_epdc_parse_dt / _set_timing / _set_screen_info / _set_temp
onyx_epdc_power_init / _powerup / _powerdown / _regulator_init
onyx_epdc_init_wavefw / _fb_fw_handler / _load_color_lut
onyx_epdc_mempool_cteate / _mempool_dump
onyx_epdc_wait_all_update_compelete
onyx_epdc_fb_wait_updates_detect / _fb_flush_updates / _fb_wait_init_complete
onyx_epdc_submit_upd_work_func / _draw_mode0 / _transform_rotation
onyx_epdc_resize_lut_produce / _resize_and_rotation_to_wfdfb
onyx_epdc_error_do / _reset / _update_wb_sg
epdc_refresh_waveform_task / _thread / epdc_task_new / epdc_msg_task
epdc_power / epdc_send_frames_restart / epdc_dump_waveform_desc
epdc_cb / epdc_mmap / epdc_ioctl
```

**mdss_mdp EPDC glue:**

```
mdss_mdp_epdc_open / _release / _thread / _thread_wait_exit
mdss_mdp_epdc_send_null_frame
onyx_mdss_mdp_epdc_init
mdp_fb_epdc / mdp_epdc_mutex
```

**DRM atomic EPDC path (this is the important discovery):**

```
drm_atomic_helper_commit_planes_epdc     0x019e79e7
drm_atomic_helper_update_plane_epdc      0x019e7a6c
drm_epdc_update                          0x019eb16b  (func @0x691318)
```

**cont-splash lifecycle — every step, now named:**

```
sde_kms_cont_splash_config               0x01acd8ee
sde_rm_cont_splash_res_init              0x01aca05f
_sde_rm_get_hw_blk_for_cont_splash       0x01aca9cc
sde_encoder_update_caps_for_cont_splash 0x01ac4e7e
sde_encoder_phys_vid_cont_splash_mode_set 0x01ac719e
sde_encoder_phys_cmd_cont_splash_mode_set 0x01ac86c3
sde_crtc_update_cont_splash_settings     0x01ac116f
_sde_kms_update_planes_for_cont_splash   0x01acdba9
_sde_kms_release_splash_buffer           0x01acc49e
_sde_kms_release_splash_resource         0x01acd0d0
dsi_display_cont_splash_config           0x01ae3067
cont_splash_region                       0x01acbcf9
sde_kms_wait_for_commit_done             0x01acd0f1
```

This names the exact routine responsible for the observed
`used in cont-splash on crtc:112` rejection and for the release path the TWRP
patch triggers: `_sde_kms_release_splash_resource()`.

Two structural facts also fell out of disassembling `drm_epdc_update`
(`0x691318`, 0x3f0 bytes): it calls helpers at `0x6907d0` and `0x68f3b8`, and
its failure path contains `mov w20, #0xffffffea` — i.e. **`-EINVAL` (-22) is
produced inside this DRM EPDC path**, matching exactly what TWRP reports from
`drmModeSetCrtc`. No `bl` caller exists for the enclosing function and no
`adrp/add` reference to its address, so it is dispatched through a callback
table rather than a direct call.

### The last unknown: why TWRP's commit never reaches the EPDC prepare step

With the symbol table recovered, the call graph around the EPDC framebuffer
attachment closes:

```
msm_framebuffer_prepare_epdc   0xd2d000   <- attaches the waveform-backed fb
   callers: 1
     0xcc815c, inside sde_connector_set_property_for_commit (0xcc7b90)
```

i.e. **the EPDC-specific framebuffer preparation is triggered from connector
*property* commit, not from `drmModeSetCrtc`.** Disassembling that function
locates the exact branch:

```
cc7ef0:  bl   0x694078                    get value for property w21
cc7ef4:  str  x0, [x20, #128]
cc7f00:  cbnz x21, 0xcc8158               property value present -> EPDC path
cc7f04:  cbnz x0,  0xcc8158
...
cc8158:  ldrb w1, [x19, #2664]            connector's EPDC flag
cc815c:  bl   0xd2d000                    msm_framebuffer_prepare_epdc
```

A legacy `drmModeSetCrtc`/`drmModePageFlip` only sets the framebuffer and mode;
it never writes a connector property, so `sde_connector_set_property_for_commit`
is not entered for the relevant property and `msm_framebuffer_prepare_epdc` is
never called. That is the concrete reason the EPDC never gets a waveform-backed
scanout buffer from TWRP, and why every commit ends in `-110`/`-22`.

Reaching it would require making a full **atomic** commit that also sets the
connector property this branch tests (the same property SurfaceFlinger sets).
That is a different API surface from `drmModeSetCrtc`, which is why none of the
mode/format/CRTC/CONNECTOR adjustments tried so far could help.

Two further splash-related routines are now named as well:

```
dsi_display_splash_res_cleanup   0xd16b98   (called from dsi_display_prepare, dsi_display_enable)
msm_framebuffer_prepare_epdc     0xd2d000
```

and `.rodata` also exposes `dsi_display_splash_res_cleanup`, confirming that a
splash teardown exists at the DSI layer, separate from the SDE
`_sde_kms_release_splash_resource` path.

### v16: switching to an atomic commit, now that the missing hook is known

Because `msm_framebuffer_prepare_epdc` is only reached from
`sde_connector_set_property_for_commit`, a legacy `drmModeSetCrtc` can never make
the EPDC scan out. The backend therefore gained a real atomic path:

```c
drmModeAtomicAlloc()
drmModeCreatePropertyBlob(mode)          /* MODE_ID blob */
drmModeAtomicAddProperty(connector, CRTC_ID, crtc->crtc_id)
drmModeAtomicAddProperty(connector, MODE_ID, blob_id)
drmModeAtomicAddProperty(connector, ACTIVE,  1)
drmModeAtomicAddProperty(connector, FB_ID,   surface->fb_id)   /* if present */
drmModeAtomicCommit(fd, req, DRM_MODE_ATOMIC_ALLOW_MODESET, NULL)
```

It is used as a fallback whenever the initial `drmModeSetCrtc` returns non-zero,
so the existing behaviour is preserved on devices where SetCrtc works and only
this one takes the new path.

The connector property table is also dumped at init so the exact vendor
property names and ids are visible in the field:

```
drm: connector <id> property <id> '<NAME>' flags=0x<n> value=<v>
drm: atomic props CRTC_ID=.. MODE_ID=.. ACTIVE=.. FB_ID=..
drmModeAtomicCommit returned <ret>
drm: atomic fallback returned <ret>[ (accepted)]
```

If the vendor's EPDC trigger is one of the standard properties this is enough to
reach it. If it is a private property, its name will now appear in the dump and
can be added to the request by name.

### v17: the exact trigger is the connector FB_ID property

`sde_connector_set_property_for_commit()` dispatches on the property index with a
second-level jump table:

```
cc7d20: sub  w8, w0, #0x5            idx = prop - 5
cc7d24: cmp  w8, #0x10               valid 5..21
cc7d2c: adrp x9, 0x1726000 ; #0x1cc  jump table @ 0x17261cc
cc7d40: br   x10
```

Decoded table (`0x17261cc`, base `0xcc7d44`):

| prop | target | notes |
| --- | --- | --- |
| 5 | `0xcc7d44` | |
| **6** | **`0xcc7ea0`** | **the EPDC path** |
| 7 | `0xcc7f28` | |
| 12 | `0xcc8018` | |
| 13, 14 | `0xcc8124`, `0xcc8134` | |
| 21 | `0xcc8144` | |
| others | `0xcc8418` | no-op |

Prop 6's handler contains:

```
cc7ef0:  bl   0x694078                  fetch value for the property
cc7ef4:  str  x0, [x20, #128]           store as the connector's fb_id
cc7f00:  cbnz x21, 0xcc8158             value present -> EPDC branch
cc8158:  ldrb w1, [x19, #2664]          connector EPDC flag
cc815c:  bl   0xd2d000                  msm_framebuffer_prepare_epdc
```

and its diagnostic string is `cleared fb_id`. So **prop slot 6 is `FB_ID`**, and
writing the connector's `FB_ID` property is what makes the driver attach the
waveform-backed scanout buffer.

`drmModeSetCrtc` passes `FB_ID` as an ioctl argument, never as a *property*, so
this branch was never entered. The atomic path added in v16 does set it, but only
when the property existed; v17 makes **`FB_ID` mandatory** and logs it:

```
drm: atomic props CRTC_ID=.. MODE_ID=.. ACTIVE=.. FB_ID=..
drm: atomic FB_ID=<fb> for connector <id>
drmModeAtomicCommit returned <ret>
```

If `FB_ID` is missing from the connector's property list the commit is aborted
with `drm: atomic commit needs FB_ID too (fb_id_prop=0)` rather than silently
proceeding on a path that cannot work.

### v18: the property hook is reached through an ops table, so verify at runtime

Tracing who invokes `sde_connector_set_property_for_commit` (`0xcc7b90`) by every
static mechanism available in a raw `Image` gives a surprising result:

| method | result |
| --- | --- |
| `bl` immediate | **one caller**, `0xcbce04` inside `sde_kms_pm_suspend` |
| 64-bit pointer in data | none |
| `adrp`+`add` | none |
| `adr` (PC-relative) | none |

The single direct caller being a *power-management* routine means the atomic
commit path does not call it directly: SDE dispatches connector properties
through its `ops` table (the struct captured at `0xcc7b80`-style offsets), so the
reference is a table entry a raw image does not expose as a code pointer.

Two consequences:

1. The v17 change (mandatory connector `FB_ID` in the atomic request) is still
   the right move — `FB_ID` is prop slot 6 and its handler is the only one that
   reaches `msm_framebuffer_prepare_epdc`.
2. Whether the driver actually invokes it for an atomic commit can only be
   settled at runtime, because the dispatch is indirect.

So v18 adds an explicit before/after probe around the atomic commit instead of
more static guessing. The device log will show, in order:

```
drm: atomic props CRTC_ID=.. MODE_ID=.. ACTIVE=.. FB_ID=..
drm: atomic FB_ID=<fb> for connector <id>
drmModeAtomicCommit returned <ret>
```

and the corresponding dmesg line decides the next step:

| dmesg | meaning |
| --- | --- |
| `msm_framebuffer_create_waveform` appears | the hook ran, the EPDC got its waveform buffer — chain complete |
| only `sde_crtc_enable` for crtc112, no waveform line | the property hook was not invoked; the ops-table path needs another property |
| `used in cont-splash on crtc:112` still printed | the splash reservation outlived the release attempt |

### v18: atomic commit now runs unconditionally

Because the property hook is dispatched through the SDE ops table, the only way
to settle whether an atomic commit reaches it is to actually issue one. v18
therefore runs the atomic commit **after** the legacy `SetCrtc`, regardless of
whether `SetCrtc` returned 0:

```c
ret  = drm_enable_crtc(...);            /* legacy */
aret = drm_atomic_set_mode(...);        /* always, carries connector FB_ID */
printf("drm: atomic commit (after SetCrtc ret=%d) returned %d%s\n", ret, aret, ...);
```

A successful `SetCrtc` with no waveform buffer is precisely the frozen state, so
"SetCrtc worked" is not a reason to skip the property write.

Subsequent frames use the atomic path too once it has succeeded once:

```c
if (pageslip failed) {
    if (atomic_ok != 0) {
        ret = drm_atomic_set_mode(... current buffer ...);
        atomic_ok = (ret == 0) ? 0 : 1;
        if (atomic_ok == 0) { current_buffer ^= 1; return draw_buf; }
        printf("drm: atomic per-frame commit failed ret=%d, using SetCrtc\n", ret);
    }
    ret = drmModeSetCrtc(...);
}
```

so a working atomic path is used for every refresh, not just the first one.

Log lines to look for:

```
drm: POKEFIX-drm-select-v14
drm: connector <id> property <id> 'FB_ID' ...
drm: atomic props CRTC_ID=.. MODE_ID=.. ACTIVE=.. FB_ID=..
drm: atomic FB_ID=<fb> for connector <id>
drm: atomic commit (after SetCrtc ret=?) returned ?
```

### v19: complete cont-splash call graph, and the FIFO the stock init makes

With the recovered symbol map the whole cont-splash layer can now be laid out
with its callers:

| function | address | callers |
| --- | --- | --- |
| `sde_kms_cont_splash_config` | `0xcbd240` | (via callback table) |
| `sde_crtc_update_cont_splash_settings` | `0xc93658` | `sde_kms_cont_splash_config` |
| `sde_encoder_update_caps_for_cont_splash` | `0xca0cd0` | `0xc8e2e0`, `0xc8e494` |
| `sde_rm_cont_splash_res_init` | `0xcb09c0` | `0xcb0368` |
| `sde_kms_wait_for_commit_done` | `0xcbb900` | (via callback table) |
| `dsi_display_cont_splash_config` | `0xd168f8` | (via callback table) |
| `dsi_display_splash_res_cleanup` | `0xd16b98` | **`dsi_display_prepare` (`0xd14408`), `dsi_display_enable` (`0xd1d088`)** |

The important line is the last one: **`dsi_display_enable()` already calls
`dsi_display_splash_res_cleanup()`**. The DSI layer tears its splash down as part
of a normal enable, so a healthy enable path clears the splash itself and the
manual "release the main CRTC first" step added in v7 is not what makes this
work. It is kept because it is harmless and helps when the CRTC is still held by
`msm_lastclose`, but the authoritative teardown is inside the driver.

`msm_framebuffer_prepare_epdc` (`0xd2d000`) remains reachable only from
`sde_connector_set_property_for_commit` (`0xcc815c`), which is dispatched through
the SDE ops table — the one link a raw `Image` cannot resolve, because the table
entries need runtime relocation. Every other display function in the chain now
has a name, an address and a caller.

**Stock-init compatibility.** `vendor/etc/init/hw/init.onyx.rc` creates a FIFO
before touching the display:

```
mkdir /dev/onyx/ 0777 system system
exec - system system -- /system/bin/mkfifo /dev/onyx/listener
chmod 666 /dev/onyx/listener
```

Recovery now creates the same node (`mkdir /dev/onyx` + `mkfifo ... 0666`) in its
`on init` block, so any onyx userspace component that expects it finds it.

### v20: two concrete bugs found from real device logs

`dmesg3.log` / `recovery3.log` brought the first successful CRTC bring-up and two
distinct defects.

**Good news first — the CRTC mapping is finally correct:**

```
drm: connector 46 possible crtc 75  (mode_valid=0, planes=0)
drm: connector 46 possible crtc 112 (mode_valid=1, planes=0)
drm: connector 46 -> crtc 112 (mode matches 301x769)
drm: cached crtc 112 in /tmp/pokefix_crtc_id
drm: initial SetCrtc on crtc 112 returned 0
```

`SetCrtc` returns **0** — the `-22` that plagued every earlier attempt is gone.

**Defect 1 — pixel format silently fell back to RGB565.** The log shows

```
setting DRM_FORMAT_RGB565 and GGL_PIXEL_FORMAT_RGB_565
```

`libminuitwrp_defaults.go` only implements three values for
`TARGET_RECOVERY_PIXEL_FORMAT`:

```go
case "ABGR_8888": cflags = append(cflags, "-DRECOVERY_ABGR")
case "RGBX_8888": cflags = append(cflags, "-DRECOVERY_RGBX")
case "BGRA_8888": cflags = append(cflags, "-DRECOVERY_BGRA")
/* no "RGBA_8888" case at all */
```

A previous round set `RGBA_8888` while trying to match the vendor's AB24, so the
switch fell through and the build used the default 16-bit RGB565. Restored to
`ABGR_8888`, which maps to `DRM_FORMAT_RGBA8888` and is the only implemented
choice producing a 32bpp buffer. Verified in the rebuild:
`setting DRM_FORMAT_RGBA8888`.

**Defect 2 — tearing down the main CRTC broke the DSI clocks.** The kernel log
shows the panel never gets its post-enable command set:

```
[7.483603] client_name[crtc112] sde_crtc_enable
[7.485362] dsi_link_hs_clk_set_rate(): ... is_cont_splash_enabled[1]
[7.486468] dsi_display_prepare: [qcom,mdss_dsi_epdc_cmd] failed to enable DSI link clocks, rc=-22
[7.489902] dsi_host_transfer: failed to enable all DSI clocks, rc=-22
[7.489912] dsi_panel_post_enable: failed to send DSI_CMD_SET_POST_ON cmds, rc=-22
```

The same clock parameters succeed earlier at 2.474s, so the frequencies are fine;
the state is what broke. Cause: the earlier "release the main CRTC first" step
issued `drmModeSetCrtc(fb=0, connectors=NULL)`, which returns 0 but tears the CRTC
down **without running the DSI clock-manager shutdown**. The next enable then
cannot turn the link clocks back on, so `DSI_CMD_SET_POST_ON` never reaches the
panel and it stays dark while `SetCrtc` reports success.

That release step is now gone. The recovered symbol map shows the driver already
does the right thing itself — `dsi_display_splash_res_cleanup()`
(`0xd16b98`) is called from `dsi_display_enable()` (`0xd1d088`), so the splash is
torn down as part of a normal enable with the clocks in the correct state.

### v18: correcting the connector-FB_ID misconception

The property dump from the device disproved an earlier conclusion in this
document:

```
connector 46 property 1 'EDID'           value=129
connector 46 property 2 'DPMS'           value=0
connector 46 property 5 'link-status'    value=0
connector 46 property 6 'non-desktop'    value=0     <-- prop slot 6 is NOT FB_ID
connector 46 property 30 'capabilities'  value=47
connector 46 property 32 'mode_properties'
connector 46 property 33 'sde_drm_roi_v1'
...
```

The `prop - 5` jump table decoded earlier (`0x17261cc`) indexes SDE's **internal
property enumeration**, not a DRM property id. Slot 6 is `non-desktop`, and the
connector exposes no `FB_ID`, `CRTC_ID`, `MODE_ID` or `ACTIVE` at all — those live
on the CRTC/plane objects, and this driver simply does not register a connector
`FB_ID`. Saying "the trigger is connector FB_ID" was wrong; the corrected reading
is that the connector property commit path is reached through the SDE ops table,
and the property that matters is one of the SDE-specific entries in that dump.

`sde_drm_roi_v1` was checked as a candidate and rejected: both code references
(`0xc9217c`, `0xcc9470`) sit inside `capabilities` functions and concern
partial-update ROI, not waveform preparation.

The atomic request was therefore rewritten to look properties up **by name on the
object that owns them** and to report what is missing instead of assuming ids:

```c
crtc_id_prop = find_object_prop(fd, connector->connector_id,
                                DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID");
mode_id_prop = find_object_prop(fd, crtc->crtc_id,
                                DRM_MODE_OBJECT_CRTC, "MODE_ID");
active_prop  = find_object_prop(fd, crtc->crtc_id,
                                DRM_MODE_OBJECT_CRTC, "ACTIVE");
```

and a diagnostic enumerates **connector, CRTC and every plane**, including
properties whose description cannot be read back:

```
drm: connector 46 has N properties
drm: crtc 112 has N properties
drm: plane 49 has N properties
drm: <type> <id> property id=<n> UNREADABLE value=<v>
```

That last line matters: if a property exists in the object's list but
`drmModeGetProperty` returns NULL, the old dump silently hid it.

### v19: the DSI PLL was never initialised, and why an extra CRTC cycle kills it

`dmesg3.log` shows the real blocker is not the CRTC mapping but the **DSI PLL**:

```
[7.485362] dsi_link_hs_clk_set_rate(): byte_clk_rate[32119875] pix_clk_rate[21413250] is_cont_splash_enabled[1]
[7.486406] pll_is_pll_locked_14nm: DSI PLL ndx=0 status=20 PLl not ready
[7.486410] dsi_pll_enable_seq_14nm: DSI PLL ndx=0 lock failed
[7.486422] pll_vco_prepare_14nm: ndx=0 failed to enable dsi pll
[7.486430] dsi_link_hs_clk_start: Failed to prepare dsi byte clk, rc=-22
...
[7.489912] dsi_panel_post_enable: failed to send DSI_CMD_SET_POST_ON cmds, rc=-22
```

`DSI_CMD_SET_POST_ON` never reaches the panel, so the backlight is on over a
frozen panel — exactly the reported symptom.

Comparing the three device logs isolates the cause:

| log | `dsi_link_hs_clk_set_rate` non-zero | `pll_is_pll_locked` | encoder enable |
| --- | --- | --- | --- |
| `dmesg1.log` | none | **0 occurrences** | `skipping intf flush bit set as cont. splash is enabled` |
| `dmesg2.log` | none | **0 occurrences** | same skip |
| `dmesg3.log` | **`byte_clk_rate[32119875]` at 7.485s** | 20+ failures | skip happened at 2.475s, then a second enable |

So on a boot where the encoder reuses cont-splash, the PLL is **never programmed**
— the kernel's own `dsi_link_hs_clk_set_rate()` call at 1.257s passes
`byte_clk_rate[0] pix_clk_rate[0]`, i.e. it deliberately does not touch the clock,
and `sde_encoder_phys_vid_enable()` prints
`skipping intf flush bit set as cont. splash is enabled`. The panel keeps working
on whatever state the bootloader left. The moment recovery forces a real clock
(non-zero rate), the PLL has to lock from scratch and fails.

Conclusion: recovery must not cause a second enable of the same CRTC. Two things
in the tree could do that and both are now addressed:

1. the manual `drmModeSetCrtc(fb=0, connectors=NULL)` on the main CRTC (removed in
   v18),
2. the CRTC cache leaking onto the dummy connector. The device log showed

   ```
   drm: connector 29 -> crtc 112 (cached)
   drm: connector 46 -> crtc 112 (cached)
   ```

   which made `disable_non_main_crtcs()` compare 112 against 112 for *both*
   connectors and therefore disable nothing. The cache is now applied only to the
   portrait connector, i.e. the EPDC panel:

   ```c
   if (want_w && want_h && want_w < want_h) { /* portrait == the EPDC panel */
       uint32_t cached = read_cached_crtc_id();
       ...
   }
   ```

### v20: use the cont-splash scanout instead of forcing a modeset

The previous round established that this kernel never programs the DSI PLL on its
own — it calls `dsi_link_hs_clk_set_rate(0, 0)` during cont-splash and relies on
whatever state the bootloader left, and `sde_encoder_phys_vid_enable()` prints
`skipping intf flush bit set as cont. splash is enabled`. Any second enable makes
recovery request `byte_clk_rate[32119875]`, and then:

```
pll_is_pll_locked_14nm: DSI PLL ndx=0 status=20 PLl not ready
dsi_panel_post_enable: failed to send DSI_CMD_SET_POST_ON cmds, rc=-22
```

The consequence is a lit backlight over a frozen panel.

`dmesg1.log` and `dmesg2.log` contain **zero** `pll_is_pll_locked` lines, which
means on those boots the encoder was never enabled a second time at all. So the
correct strategy is not to "enable the panel properly" but to **keep the
scanout the kernel already established and only replace its framebuffer**.

`drmModeCrtc` carries `buffer_id`, and `buffer_id != 0` means that CRTC is
already scanning something out. The backend now branches on it:

```c
printf("drm: crtc %u current buffer_id=%u mode_valid=%d\n", ...);

if (main_monitor_crtc->buffer_id != 0) {
    /* already scanning: a page flip swaps the fb without touching clocks */
    ret = drmModePageFlip(fd, crtc_id, fb_id, 0, NULL);
} else {
    /* idle: nothing to preserve, a full modeset is the only option */
    ret = drm_enable_crtc(fd, crtc, surface);
}
```

A page flip does not reprogram the mode, so the DSI clock manager is not asked
for a non-zero rate and the PLL is never involved. This is the one path that can
work on this hardware given that the PLL cannot be brought up from recovery.

The log now distinguishes the three situations directly:

| log line | meaning |
| --- | --- |
| `crtc 112 current buffer_id=<non-zero>` then `already scanning out; using page flip only` | cont-splash preserved, light path taken |
| `current buffer_id=0` then `idle; performing full modeset` | nothing to preserve; this will hit the PLL |
| `initial page flip returned -22` | the flip was rejected, so the CRTC state is unusable and a modeset is unavoidable |

### v21: the cont-splash flag decides everything (previous round's conclusion corrected)

The previous round concluded that clearing the main CRTC broke the DSI clocks and
removed that step. **That was wrong**, and `dmesg1.log` disproves it.

On a boot where clearing happened, the TWRP stage logs a *successful* clock
programming and a *successful* DSI command transfer:

```
[7.443623] client_name[crtc112] sde_crtc_enable
[7.446467] dsi_link_hs_clk_set_rate(): byte_clk_rate[32119875] ... is_cont_splash_enabled[0]
[7.446757] dsi_link_hs_clk_set_rate(): set clk end. read real byte_clk_rate[32119875]
[7.446932] dsi_panel_tx_cmd_set(): send cmd type[1] -- [dsi_panel_enable+0x64/0xd0]
[7.456513] dsi_panel_tx_cmd_set(): send cmd type[1] -- [dsi_panel_post_enable+0x6c/0xd0]
[7.552075] sde_kms_wait_for_commit_done: wait for commit done returned -110
```

The decisive line is the flag. Counting it across boots:

| log | `is_cont_splash_enabled[0]` | `[1]` |
| --- | --- | --- |
| `dmesg1.log` | **1** | 1 (only at kernel init, 1.254s) |
| `dmesg3.log` | 0 | **45** |

So the discriminator is not "did we clear the CRTC" but **whether the
`is_cont_splash_enabled` flag is 0 at the time TWRP enables the panel**:

- flag **0** -> `clk_set_rate` really lands, `dsi_panel_enable` and
  `dsi_panel_post_enable` both deliver their command sets. Only the final vsync
  wait times out.
- flag **1** -> the driver keeps trying to reuse the splash clock state, the PLL
  never locks (`status=20`), and `DSI_CMD_SET_POST_ON` cannot be sent at all.

v20 removed the clear, which is what left the flag at 1 and produced the frozen
panel with a lit backlight. v21 restores it, with the reason recorded:

```c
printf("drm: clearing crtc %u splash state before enable\n", ...);
ret = drm_disable_crtc(drm_fd, main_monitor_crtc);
printf("drm: splash clear on crtc %u returned %d\n", ...);
```

`drm_disable_crtc()` returns `int` again so the result is visible.

**Second finding from the same log:** even in the good case the commit reports
`-110`. The DSI commands were already delivered by then, so this is the final
vsync wait and not a delivery failure. The atomic commit is therefore issued with
`DRM_MODE_ATOMIC_NONBLOCK` so a missing vsync cannot stall the UI:

```c
ret = drmModeAtomicCommit(fd, req,
                          DRM_MODE_ATOMIC_ALLOW_MODESET |
                          DRM_MODE_ATOMIC_NONBLOCK, NULL);
```

### v22: the real blocker was a startup race, not the clock path

Comparing the one boot that actually reached the panel (`dmesg1.log`) against a
failing one resolves the whole investigation. The successful boot was an early
build (`POKEFIX-drm-select-v3-geometry`) whose `SetCrtc` calls all failed with
`-22` — but the kernel's own EPDC pipeline came up afterwards and painted the
panel by itself:

```
[4.576236] fail to open /onyxconfig/waveform/waveform.wbf!
[4.576276] onyx_epdc_init_wavefw(): request_firmware_nowait [/waveform/eink_waveform.wbf]!
[4.576544] onyx_epdc_fb_fw_handler(): fw->size=256003
[4.597062] o_w_p_p(): OK!
[4.597586] wait waveform_load_done end.
[4.597604] mdss_mdp_epdc_thread: start!!
[4.598437] create framebuffer: ... (301x769@AB24) ... stride[1204]
[4.598456] msm_framebuffer_create_waveform(): allocating waveform framebuffer 925876 bytes
[4.598462] mdss_mdp_epdc_send_null_frame: send out null frame!!!
[4.600242] sde_encoder_phys_vid_enable(): skipping intf flush ... cont. splash is enabled
[4.600633] dsi_panel_tx_cmd_set(): send cmd type[1] -- [dsi_panel_post_enable+0x6c/0xd0]
```

That is the complete EPDC bring-up, including the waveform framebuffer that
earlier rounds hunted for via atomic connector properties. **It is not
triggered by any DRM ioctl — the driver does it on its own, ~2.16 s after the
first `msm_drm_open`.**

Both logs agree on when the pipeline becomes ready:

```
dmesg1: wait waveform_load_done end.  4.597586    epdc_thread: start!!  4.597604
dmesg3: wait waveform_load_done end.  4.597680    epdc_thread: start!!  4.597700
```

But the failing boot issued its first `SetCrtc` at **2.47 s**, i.e. 2.1 s too
early, and got:

```
dsi_link_hs_clk_set_rate(): byte_clk_rate[32119875] is_cont_splash_enabled[1]
pll_is_pll_locked_14nm: DSI PLL ndx=0 status=20 PLl not ready
dsi_panel_post_enable: failed to send DSI_CMD_SET_POST_ON cmds, rc=-22
```

So the failure was a **race**: recovery opens DRM almost immediately and modesets
before the vendor pipeline has a waveform. The winning boot did not do anything
cleverer — it simply reached the CRTC at 4.6 s, after the thread had started.

Recovery now waits explicitly instead of relying on incidental timing:

```c
const unsigned epdc_wait_us = 2500 * 1000;
printf("drm: waiting %u ms for the EPDC pipeline before modeset\n", epdc_wait_us / 1000);
usleep(epdc_wait_us);
printf("drm: EPDC wait done, proceeding to modeset\n");
```

This also explains the pixel-format observation from earlier: the successful
boot's own framebuffer was `301x769@AB24` (`stride 1204`) while the failing one
built `301x769@RG16` (`stride 640`). `AB24` is what
`TARGET_RECOVERY_PIXEL_FORMAT := ABGR_8888` produces, which is why that setting is
kept.

### v23: the vendor EPDC thread owns the CRTC; recovery must only page-flip

The success sequence in `dmesg1.log` is fully kernel-driven, with recovery doing
nothing to the CRTC:

```
[4.597586] wait waveform_load_done end.
[4.597604] mdss_mdp_epdc_thread: start!!
[4.598429] msm_gem_kernel_new_waveform_buf(): allocated waveform buf ... iova[0xffa00000] size[925876]
[4.598437] create framebuffer: ... (301x769@AB24) ... stride[1204]
[4.598456] msm_framebuffer_create_waveform(): allocating waveform framebuffer 925876 bytes
[4.598462] mdss_mdp_epdc_send_null_frame: send out null frame!!!
[4.599829] client_name[crtc112] sde_crtc_enable      <- the kernel, 1.4ms after the null frame
[4.600633] dsi_panel_tx_cmd_set: send cmd type[1] -- [dsi_panel_post_enable+0x6c/0xd0]
[4.601035] o_g_w(): vmalloc wf_lut[0] = part[...] full[...]
```

`mdss_mdp_epdc_thread` allocates the waveform buffer, sends the null frame and
enables `crtc112` **itself**, about 1.4 ms later. Nothing in the DRM userspace
interface triggers `msm_framebuffer_create_waveform` — the earlier hypothesis that
a connector property commit was required is wrong for this driver.

So the correct posture is:

1. open DRM early enough (as the framework does),
2. wait for that thread to finish its waveform load,
3. **do not touch the CRTC at all**,
4. swap frames with a page flip only.

The backend now behaves that way. After the wait it reports the observed CRTC
state and branches only on it:

```c
printf("drm: crtc %u current buffer_id=%u mode_valid=%d\n", ...);
if (main_monitor_crtc->buffer_id != 0) {
    printf("drm: crtc %u already scanning out; using page flip only\n", ...);
    ret = drmModePageFlip(fd, crtc_id, fb_id, 0, NULL);
} else {
    printf("drm: crtc %u idle; performing full modeset\n", ...);
    ret = drm_enable_crtc(...);
}
```

`drm_flip()` was reduced to a page flip as well:

```c
ret = drmModePageFlip(fd, crtc_id, drm_surfaces[current_buffer]->fb_id, 0, NULL);
if (ret == 0) { current_buffer ^= 1; return draw_buf; }
printf("drm: drmModePageFlip failed ret=%d, keeping frame\n", ret);
return draw_buf;      /* never NULL - the old code hung the UI */
```

If the flip is rejected the frame is simply dropped rather than falling back to a
modeset, because a modeset is precisely what breaks the panel here. The unused
`drm_atomic_set_mode()` and `find_object_prop()` were removed.

### v24: wait for the EPDC pipeline by observing it, not by sleeping

v23 waited a fixed 2500 ms. That works but is fragile: if the waveform load
runs slower on a cold boot, or faster on a warm one, the constant is either
pointless waiting or insufficient. Measured readiness is ~2.16 s after the first
`msm_drm_open`, but that is a sample, not a guarantee.

v24 polls the thing that actually matters: whether the CRTC is already scanning
out, which is exactly the state the kernel's EPDC thread leaves behind:

```c
for (int n = 0; n < max_polls && !ready; n++) {
    drmModeRes *r2 = drmModeGetResources(drm_fd);
    for each connected connector:
        if encoder_id != 0:
            if encoder->crtc_id && crtc->buffer_id != 0 -> ready = 1;
    ...
    if (!ready) usleep(poll_ms * 1000);
}
printf("drm: EPDC pipeline %s after %d ms\n", ready ? "ready" : "still not ready", elapsed);
```

- 25 polls x 200 ms = 5 s ceiling, far above the observed 2.16 s.
- Exits immediately once the CRTC reports a non-zero `buffer_id`, so a fast boot
  does not pay the full wait.
- The log states the actual observed time, which also verifies the whole
  hypothesis: if it says `still not ready` after 5000 ms, the CRTC never became
  active and the assumption that the vendor thread takes it over is wrong.

This replaced the fixed `usleep(2500 * 1000)`. No other behaviour changed.

### v25: the readiness poll was a false positive; watch for a *change*

v24 waited for `crtc->buffer_id != 0`. On this device that condition is true from
kernel init onwards, before recovery even opens DRM:

```
[1.257075] [drm] cont_splash enabled in 1 of 2 display(s)
[1.257079] sde_kms_cont_splash_config:2736 display->name = qcom,mdss_dsi_epdc_cmd
[1.257085] sde_kms_cont_splash_config:2764 for dsi-display:1 obj id crtc id = 112 enc id =45
```

Cont-splash attaches a buffer to crtc112 at 1.25 s, so `buffer_id != 0` was already
satisfied when recovery polled at ~2.4 s. The poll therefore returned "ready"
immediately and the wait did nothing — the very failure mode it was meant to
prevent.

What actually marks the vendor EPDC thread as finished is that it **re-attaches a
different, waveform-backed buffer**:

```
4.598437 create framebuffer: ... (301x769@AB24) ... stride[1204]
4.598456 msm_framebuffer_create_waveform(): 925876 bytes
```

So the poll now records the cont-splash baseline first and waits for the buffer id
to change away from it:

```c
baseline_buffer = c0->buffer_id;      /* what cont-splash installed */
...
if (c2->buffer_id != 0 && c2->buffer_id != baseline_buffer)
    ready = 1;
```

Both the baseline capture and the poll are restricted to the **portrait (EPDC)
connector**, because the landscape dummy connector owns a different CRTC and would
otherwise clobber the baseline with its own buffer id.

The log now makes both sides visible:

```
drm: baseline crtc buffer_id=<n> mode=301x769
drm: polling up to 5000 ms for the EPDC thread to re-attach its buffer
drm: EPDC thread ready after <n> ms        (or "not seen" after 5000 ms)
```

Reading it afterwards is decisive: if the baseline is non-zero and the poll
reports `ready`, the waveform buffer was attached by the thread as predicted. If
it reports `not seen` after 5 s, the thread never ran and the whole assumption
about who owns the CRTC has to be revisited.

### Finding: the missing null frame is the root cause

Counting the display-bring-up lines across the working and non-working boots
gives a clean, unambiguous comparison:

| line | `dmesg1.log` (panel works) | `dmesg3.log` (panel frozen) |
| --- | --- | --- |
| `dsi_panel_enable` command sets sent | **30** | **0** |
| `dsi_panel_post_enable` command sets | 31 | 15 (all failed) |
| `send out null frame` | **1** | **0** |
| `dsi_pll_enable: DSI PLL failed to lock` | **0** | **44** |

The working boot sent `dsi_panel_enable` 30 times, over a 167 s window
(4.597 -> 166.98), i.e. the panel was actively refreshed in a loop. The failing
boot never sent a single `dsi_panel_enable`.

The single line that separates them is:

```
[4.598462] mdss_mdp_epdc_send_null_frame: send out null frame!!!
```

In the good boot this runs 4 ms after the waveform framebuffer is allocated,
then `sde_crtc_enable` follows 1.4 ms later, then `dsi_panel_post_enable`
succeeds. In the failing boot it never runs at all, and instead every subsequent
DSI attempt reports `failed to lock` / `failed to send DSI_CMD_SET_POST_ON`.

So the picture is: `send_null_frame` is what arms the DSI link. Without it the
panel has no link, no clocks are ever programmed for a real transfer, and the
PLL failures are a downstream symptom rather than the cause.

This is consistent with the earlier finding that the vendor EPDC thread owns the
CRTC: the thread must first finish loading the waveform and send its null frame
before recovery is allowed to touch anything. The v24/v25 polls wait for the
thread to re-attach a buffer, which is the observable signal that it has run to
that point.

### v26: closing the DRM fd is what kills the panel

The working and failing boots start the vendor EPDC thread at exactly the same
moment, so the difference is not the thread itself but **what runs before it**:

| event | `dmesg1.log` (works) | `dmesg3.log` (frozen) |
| --- | --- | --- |
| first `msm_lastclose: begin` | **5.083 s** | **3.553 s** |
| `mdss_mdp_epdc_thread: start!!` | 4.598 s | 4.598 s |
| `send out null frame` | **yes (4.598 s)** | **never** |

Both traces show the same `msm_lastclose` backtrace, fired from a task exit:

```
____fput+0xc/0x18
task_work_run+0x8c/0xb0
do_exit+0x3f4/0xa00
do_group_exit+0x8c/0xa0
get_signal+0x7c8/0x958
```

i.e. `msm_postclose()` (`0xd2fda8`) running because the last user of
`/dev/dri/card0` went away. In the working boot that happened at 5.08 s, *after*
the thread had already sent its null frame. In the failing boot recovery closed
the fd at 3.55 s, the driver was torn down, and when the thread started 1 s later
it had no display state to attach to and never sent the null frame — which
v25's counting established is the prerequisite for `DSI_CMD_SET_POST_ON`.

The close came from `drm_exit()`:

```c
static void drm_exit(minui_backend* backend __unused) {
    drm_disable_crtc(...);
    ...
    close(drm_fd);      /* -> msm_postclose -> msm_lastclose */
    drm_fd = -1;
}
```

v26 stops closing it:

```c
printf("drm: keeping drm_fd %d open for the vendor EPDC thread\n", drm_fd);
drm_destroy_surface(drm_surfaces[0]);
drm_destroy_surface(drm_surfaces[1]);
if (main_monitor_crtc)      drmModeFreeCrtc(main_monitor_crtc);
if (main_monitor_connector) drmModeFreeConnector(main_monitor_connector);
main_monitor_crtc = NULL;
main_monitor_connector = NULL;
/* drm_fd intentionally stays open */
```

The surfaces and the CRTC/connector handles are still released; only the open
file description is kept, which is what prevents `msm_lastclose` from running
before the EPDC thread has armed the DSI link.

### v27: reuse the DRM descriptor across TWRP's stage exec

v26 stopped closing `drm_fd`, but TWRP re-enters itself with `exec`, which
replaces the process image and resets the `static int drm_fd` to `-1` while
leaving the open file descriptor in the table. The next stage would therefore
call `open("/dev/dri/card0")` again and get a **second** handle to the same
device: the driver would stay alive because of the leaked first one, yet every
ioctl would now travel over a fresh description instead of the shared state the
vendor EPDC thread was set up against.

The descriptor number is now persisted the same way the CRTC id is:

```c
#define POKEFIX_FD_CACHE "/tmp/pokefix_drm_fd"

static int read_cached_fd(void) {
    FILE *f = fopen(POKEFIX_FD_CACHE, "r");
    int fd = -1;
    if (!f) return -1;
    if (fscanf(f, "%d", &fd) != 1) fd = -1;
    fclose(f);
    // Confirm it is still open in *this* process before reusing it.
    if (fd < 0 || fd > 65535 || fcntl(fd, F_GETFD) == -1) return -1;
    return fd;
}
```

`drm_init()` now starts with:

```c
drm_fd = read_cached_fd();
if (drm_fd >= 0) {
    drmGetCap(drm_fd, DRM_CAP_DUMB_BUFFER, &drm_fd_cap);
    if (drm_fd_cap != 0) {
        res = drmModeGetResources(drm_fd);
        if (res) goto have_device;      /* reuse the handle */
    }
    /* otherwise fall back to opening it normally */
    close(drm_fd);
    drm_fd = -1;
}
```

The `fcntl(F_GETFD)` check makes the reuse safe: if the cached number is no longer
valid in the current process (different fd table after a real reboot, or the
file was closed elsewhere) it simply reopens. Both paths log what they did:

```
drm: reusing drm_fd <n> from a previous stage
drm: cached drm_fd <n> lacks dumb buffers; reopening
drm: cached drm_fd <n> gave no resources; reopening
```

The new descriptor is written to `/tmp/pokefix_drm_fd` at `have_device`, so the
next stage can pick it up. Combined with v26, recovery now keeps exactly one open
DRM handle across all stages — the one the vendor EPDC thread built its panel
state against.

### v28: white screen at full brightness was a stride/channel mismatch

`dmesg4.log` shows the display link is finally healthy — the panel is being
driven and the failures that plagued earlier boots are gone:

```
[4.601606] dsi_panel_tx_cmd_set(): send cmd type[1] -- [dsi_panel_post_enable+0x6c/0xd0]
[15.994576] dsi_panel_tx_cmd_set(): send cmd type[1] -- [dsi_panel_enable+0x64/0xd0]
[16.004145] dsi_panel_tx_cmd_set(): send cmd type[1] -- [dsi_panel_post_enable+0x6c/0xd0]
```

`failed to send DSI_CMD_SET_POST_ON` appears **0 times**, and `enable` +
`post_enable` pairs repeat successfully — the panel is receiving commands. What
remained was a white screen at full brightness, and the reason is the framebuffer
geometry, not the link:

| | TWRP-built framebuffer | kernel EPDC scanout |
| --- | --- | --- |
| fourcc | `RA24` (`DRM_FORMAT_RGBA8888`) | `AB24` (`DRM_FORMAT_ABGR8888`) |
| stride | **1280** | **1204** |

Both the channel order and the stride disagree. With a stride 76 bytes wider than
the panel's, every scanned row starts at the wrong offset, so the panel reads
shifted garbage that renders white — while the backlight is at 255, matching the
reported symptom exactly.

Root cause of the misconfiguration: minui's name mapping is inverted relative to
the fourcc values.

```
TARGET_RECOVERY_PIXEL_FORMAT := ABGR_8888
    -> -DRECOVERY_ABGR -> DRM_FORMAT_RGBA8888     ('RA24')   <- wrong for this panel

TARGET_RECOVERY_FORCE_PIXEL_FORMAT := RGBA_8888
    -> -DRECOVERY_RGBA -> DRM_FORMAT_ABGR8888     ('AB24')   <- what the panel wants
```

`BoardConfig.mk` now sets the **force** variable, so the compiled-in format is
`DRM_FORMAT_ABGR8888`, which yields stride 1204 and matches the vendor's own EPDC
framebuffer. The `base_format` stays `GGL_PIXEL_FORMAT_BGRA_8888`, matching the
combination the one successful boot used.

### v29: the remaining white screen was a pitch (stride) mismatch

The format fix worked — `dmesg5.log` now shows TWRP building AB24 buffers, the same
fourcc the panel wants:

```
create framebuffer: ... (301x769@AB24) pixel_format[875708993] ... stride[1280]
```

But the screen was still white, and the stride column exposes why. Sorting the
same boot's framebuffer creations by origin:

| created by | fourcc | stride |
| --- | --- | --- |
| kernel, `msm_framebuffer_create_waveform()` (6 buffers at 1.49 s) | `AB24` | **1204** |
| TWRP, `DRM_IOCTL_MODE_CREATE_DUMB` (all later buffers) | `AB24` | **1280** |

1204 is `301 * 4`, i.e. tightly packed. 1280 is what `CREATE_DUMB` returns after
the driver's alignment. With a 76-byte wider stride the panel, which scans in
1204-byte rows, reads every row shifted — producing uniform white rather than a
recognisable (if colour-swapped) image.

`drmModeAddFB2()` takes the pitch explicitly, so the backend now registers the
packed stride instead of blindly using the dumb-buffer pitch:

```c
uint32_t packed_pitch = (uint32_t)width * (create_dumb.bpp / 8);
if (packed_pitch <= create_dumb.pitch)
    create_dumb.pitch = packed_pitch;
```

`surface->base.row_bytes` follows the same value, so drawing and scanout agree.
The log shows which branch was taken:

```
drm: using packed pitch 1204 instead of dumb pitch 1280
```

Note this is only safe because `packed_pitch <= create_dumb.pitch`; when the
driver's alignment is *smaller* than packed (not a real case for 32bpp here) the
code keeps the dumb pitch and says so, rather than under-running the allocation.

### On-device debugging: the real abort, and the vendor EPDC update path

With adb available on the bench several things were settled that no amount of
static analysis could have.

**The abort loop had nothing to do with DRM.** `logcat` shows the actual failure:

```
I recovery: fscrypt_mount_metadata_encrypted: /data 0
I recovery: metadata_key_dir/key: /metadata/vold/metadata_encryption/key
F recovery: Check failed: serviceManager Could not retrieve ServiceManager
F libc    : Fatal signal 6 (SIGABRT), code -1 (SI_QUEUE) in tid 3644 (recovery)
E mdss_mdp_epdc_release: caller[msm_release+0x4c/0x2e8] task[recovery].
I init    : Service 'recovery' (pid 3644) received signal 6
```

The `CHECK(serviceManager)` is
`hardware/interfaces/keymaster/4.1/support/Keymaster.cpp:125` inside
`Keymaster::enumerateAvailableDevices()`. TWRP has no hwbinder servicemanager, so
the first wrapped-key metadata decrypt attempt aborted the whole process and init
restarted it every ~6 s. Patched (patch 0003) to log and return an empty HAL set
instead, after which `signal 6` count drops to **0** and recovery stays up.

**`/dev/ebc` exists.** Earlier static work concluded the EPDC controls were not
reachable from userspace; the device shows otherwise:

```
crw-rw-rw- 1 root graphics 226,   0 /dev/dri/card0
crw-rw-rw- 1 root graphics 226, 128 /dev/dri/renderD128
crw------- 1 root root      10,  54 /dev/ebc
```

`/dev/ebc` is misc device 54 and maps to the `0x7000`-style ioctl dispatcher
decoded earlier (`epdc_ioctl` @ `0x53f4f8`).

**The vendor updates the panel through plane properties.** `vendor/lib64/libsdedrm.so`
exports

```
DRMPlane::SetEpdcUpdCnt       -> EPDC_UPDATE_CNT
DRMPlane::SetEpdcUpdParmsAddr -> EPDC_UPDATE_PARMS_ADDR
DRMConnector::SetROI          -> sde_drm_roi_v1
DRMCrtc::SetROI               -> sde_drm_roi_v1
```

and the bench log confirms those properties exist on planes 49/65/68/72
(`EPDC_UPDATE_PARMS_ADDR flags=0x2`, `EPDC_UPDATE_CNT flags=0x2`). SurfaceFlinger
drives the EPDC by writing an update-parameters blob into these and committing;
a plain modeset does not.

**Current device state (v35):** `signal 6` count 0, `card0-DSI-2: enabled`,
recovery running, backlight writable. Remaining: our framebuffer is not accepted
onto the panel. Two concrete failures:

```
drm: crtc 112 state before first commit: buffer_id=0 mode_valid=1
drmModeSetCrtc failed ret=-22
drm: SetCrtc placed fb 128 on crtc 112 (ret=-22)
drm: first page flip returned -16
```

with the kernel explaining the -22:

```
_sde_crtc_validate_src_split_order:1267 [sde error]invalid src split cfg, stage:0 left:65 right:49
sde_crtc_atomic_check:5143 [sde error]crtc112 failed pstate check -22
```

i.e. the plane pair 65/49 (the two multi-rect halves of the same LM) is not in a
state the src-split validator accepts at the moment recovery commits — right
after the vendor thread's own enable. v36 retries the SetCrtc until the CRTC
accepts it.

### Connector selection (still relevant)

### The fix

`bootable/recovery/minuitwrp/graphics_drm.cpp` (kept as a device-tree patch,
applied in the build tree):

1. Connector ranking now prefers the connector with the most distinct modes
   and then the largest mode area, instead of taking the first connected one.
   The dummy panel exposes a single 1024x758 mode; the real panel exposes a
   richer mode set. No connector index is hardcoded.
2. `disable_non_main_crtcs()` no longer dereferences a NULL CRTC for
   connectors that have no encoder (the original code would crash).

Backlight: `TW_BRIGHTNESS_PATH` now points at
`/sys/class/backlight/panel1-backlight/brightness` (the real connector).
Writing `panel0-backlight` leaves the visible panel dark, which was a second,
independent cause of a black screen.

Geometry: `OF_SCREEN_W=758`, `OF_SCREEN_H=1024`, `OF_STATUS_H=80`, matching
`wm size` on the device. The theme stays `portrait_hdpi`.

E-ink: `TW_NO_SCREEN_BLANK := true` — an EPDC blank/powerdown leaves the panel
showing nothing until a full waveform refresh.

### Build trap: stale ramdisk libraries

Recovery's ramdisk libraries are installed by the `relink_libraries` phony
target, which runs once and then leaves a `relink_libraries-timestamp`. An
incremental rebuild after changing `libminuitwrp` therefore keeps the **old**
`recovery/root/system/lib64/libminuitwrp.so`, and the fixed DRM logic never
reaches `recovery.img` even though the build reports success and
`system/lib64/libminuitwrp.so` is new.

`build-orangefox.sh` now compares the built library with the installed one and
drops the relink stamps when they differ, so the patch is always carried into
the image. Verify inside the produced image:

```sh
strings -a recovery/root/system/lib64/libminuitwrp.so | grep 'drm: selected connector'
```

### Why there is no fbdev fallback here

The old tree assumed `/dev/graphics/fb0` existed as a fallback. It does not:
`onyx_epdc_fb` feeds `msm-drm` rather than registering a legacy fbdev on this
configuration. Recovery must win on DRM; there is nothing to fall back to.

## 2. Mount points

Original tree had four separate, conflicting fstab copies
(`recovery.fstab`, `recovery/root/fstab.emmc`, `recovery/root/vendor/etc/fstab.emmc`)
in three different formats, and `BoardConfig.mk` pointed TWRP at the
vendor-style one. TWRP's parser expects either v1 (`mountpoint fstype device`)
or the Android v2 layout (`src mountpoint fstype mnt_flags fs_mgr_flags`), and
the copied vendor file had already been hand-trimmed, so `logical`/`avb`
entries lost their block devices and `/data` lost its encryption options.

Fix:

- One fstab: `recovery/root/system/etc/recovery.fstab`, a v2 fstab used by
  both `fs_mgr` and TWRP. `TARGET_RECOVERY_FSTAB` points at it.
- TWRP-only flags (`display=`, `backup=`, `wipeingui`, `flashimg`,
  `removable`, and a duplicate of the crypto options) live in
  `recovery/root/system/etc/twrp.flags`, which
  `TWPartitionManager::Process_Fstab()` merges by mount point.
- SD card is vold-managed again instead of a hardcoded `/dev/block/mmcblk1p1`:
  `/devices/platform/soc/4784000.sdhci/mmc_host*` with
  `voldmanaged=sdcard1:auto`. (`4784000` is the SDHCI instance the device
  actually probes; `4744000` is the disabled one in `dtb.img`.)
- `/onyxconfig` and `/mnt/vendor/persist` restored for the Onyx config and
  sensor calibration data.

---

## 3. FBEv2 decryption

Stock vendor fstab (recovered from git history) uses:

```
/dev/block/bootdevice/by-name/userdata /data f2fs ...
    fileencryption=aes-256-xts:aes-256-cts:v2+emmc_optimized+wrappedkey_v0,
    metadata_encryption=aes-256-xts:wrappedkey_v0,
    keydirectory=/metadata/vold/metadata_encryption
```

The generated recovery fstab had dropped all four of those options; without
`fileencryption` TWRP never sets `fbe.contents`/`fbe.filenames`, and without
`keydirectory` it never treats the device as FBE
(`TWPartition::Setup_Data_Partition` → `Set_FBE_Status`). Decryption could not
have worked.

Restored, plus:

- `TW_INCLUDE_CRYPTO`, `TW_INCLUDE_CRYPTO_FBE`,
  `TW_INCLUDE_FBE_METADATA_DECRYPT`, `BOARD_USES_METADATA_PARTITION`,
  `BOARD_USES_QCOM_FBE_DECRYPTION`.
- `/metadata` gets `wait,check,formattable,wrappedkey,first_stage_mount`.
- `/dev/qseecom` (`0660 system drmrpc`) and `/dev/ion` (`0664 system system`)
  permissions in `ueventd.qcom.rc`; `qseecomd` is started from the recovery
  ramdisk and needs both.
- `device/qcom/twrp-common` emits `import /init.recovery.services.qcom_decrypt*.rc`
  but no manifest project ships those files. The tree now provides
  declaration-free placeholders so the imports resolve (the actual services
  stay inline in the `.qcom_decrypt*.rc` that import them, already trimmed by
  `service_cleanup.bash` to the blobs present).
- Same for `init.recovery.mksh.rc` and `init.recovery.vold_decrypt.rc`, which
  `/init.rc` imports unconditionally but whose install rules did not fire in
  this manifest.

### Blobs pulled from the device

Both were missing from the original extraction and are now in
`recovery/root/vendor/lib64/`:

| Library | Size | Needed by |
| --- | --- | --- |
| `libqtikeymaster4.so` | 151096 | `android.hardware.keymaster@4.1-service-qti` |
| `vendor.qti.hardware.qseecom@1.0.so` | 151280 | `vendor.qti.hardware.qseecom@1.0-service` |

Both are aarch64, Android 30 (`ELF 64-bit LSB shared object, ARM aarch64`).
They were pulled from `/vendor/lib64/` and `/system_ext/lib64/` respectively;
note that `vendor.qti.hardware.qseecom@1.0.so` lives in **system_ext** on this
device, not in `/system/lib64` as the earlier instructions assumed. Verify with:

```sh
./extract-files.sh --verify-only      # expects: All required dependencies resolved.
```

The device fstab also confirms `metadata` uses
`wait,check,formattable,first_stage_mount` **without** `wrappedkey`; our copy now
matches that exactly, and `wrappedkey_v0` is carried in the `/data`
`fileencryption=`/`metadata_encryption=` options instead.

The QTI composer service's ~18 private libraries are still not shipped. That is
intentional: TWRP never execs the composer, so they are reported as
informational by the verification step.

## 4. Verifying on the device

Flash the OrangeFox zip (or the image to the recovery slot), boot recovery, then:

```sh
adb devices -l                     # expect Poke5S, "device" (not unauthorized)
adb shell 'cat /proc/cmdline'      # confirm androidboot.dtbo_idx / dsi_display0
adb shell 'ls -l /sys/class/drm'
for c in card0-DSI-1 card0-DSI-2; do
  adb shell "cat /sys/class/drm/$c/status /sys/class/drm/$c/enabled /sys/class/drm/$c/modes"
done
adb shell 'cat /sys/class/backlight/panel1-backlight/brightness'
adb shell 'ls -l /dev/qseecom /dev/ion'
adb shell 'getprop ro.crypto.state; getprop ro.crypto.type'
adb shell 'cat /tmp/recovery.log' | grep -iE 'Using .*graphics|drm|fbe|metadata|keydirectory|qseecom'
```

What correct looks like:

- `Using drm graphics.` — and DSI-2 (EPDC, ~758x1024) still `enabled`, not
  switched off. That is the whole display fix.
- `panel1-backlight` non-zero (255 default).
- No `/dev/fb*`; do not expect an fbdev fallback on this kernel.
- `/dev/qseecom` present, owner `system:drmrpc`.
- Recovery log showing `fbe.contents` / `fbe.filenames` and the
  keydirectory from the fstab when /data is mounted.

---

## 5. 9008 full-flash backup coverage (`original/backup_dir.7z`)

Contents: 79 `.bin` files + `rawprogram0.xml`, 30.3 GB uncompressed / 4.33 GB
LZMA2 solid. Parsed GPT (`gpt_main0.bin`) and `rawprogram0.xml` agree
completely: **every GPT partition has a matching file and every file has a
matching GPT partition — no missing and no extra partitions.**

### What the backup does NOT cover

**1. ~976.7 MiB of unallocated space inside the usable area.**

Usable range is LBA 34..61194206 (29.18 GiB); the partitions only sum to
28.23 GiB. The gaps are mostly deliberate alignment padding between A/B slots,
but they are not backed up:

| sectors | size | before |
| --- | --- | --- |
| 34–131071 | 64.0 MiB | `xbl_a` |
| 145408–262143 | 57.0 MiB | `xbl_config_a` |
| 262656–393215 | 63.8 MiB | `tz_a` |
| 401408–524287 | 60.0 MiB | `tz_b` |
| 532480–655359 | 60.0 MiB | `rpm_a` |
| 656384–786431 | 63.5 MiB | `rpm_b` |
| 787456–917503 | 63.5 MiB | `hyp_a` |
| 918528–1048575 | 63.5 MiB | `hyp_b` |
| 9831424–9961471 | 63.5 MiB | `vbmeta_system_a` |
| 11514112–11534335 | 9.9 MiB | `ssd` |
| 12014864–12058623 | 21.4 MiB | `devinfo` |
| 12060680–12189695 | 63.0 MiB | `apdp` |
| 12273440–12320767 | 23.1 MiB | `limits` |
| 12322824–12451839 | 63.0 MiB | `logfs` |
| 12603392–12713983 | 54.0 MiB | `vbmeta_a` |
| 12718840–12845055 | 61.6 MiB | `modemst1` |
| 12853248–12976127 | 60.0 MiB | `fsg` |
| 12980224–13107199 | 62.0 MiB | `fsc` |

These hold no partition data (probability of anything useful is very low), but a
true "bit-for-bit whole disk" image would include them.

**2. The GPT headers themselves are truncated.**

`gpt_main0.bin` is only 11264 bytes (22 sectors) but the table spans 34 sectors
(entry array = 2 + 80×128/512 = 22, plus header block). `gpt_backup0.bin` is
10240 bytes (20 sectors) where 33 are expected. Parsing recovers 77 of 80
entries and the trailing three are lost. The partition *data* is unaffected —
`rawprogram0.xml` has the authoritative layout — but you cannot restore the GPT
byte-for-byte from these two files.

**3. No partition-table-independent image of the whole LUN.** There is no
`0..NUM_DISK_SECTORS` raw dump, so the above gaps and the GPT padding are simply
absent.

### Content sanity notes

Several stock partitions are entirely or almost entirely zero-filled, meaning
they hold no state on this unit (not a backup defect):

`mdtpsecapp_a/b`, `mdtp_a/b`, `keystore`, `rawdump`, `dip`, `apdp`, `spunvm`,
`limits`, `toolsfv`, `cateloader`, `logdump`, `fsg`, `fsc`, `catefv`,
`catecontentfv`, `multiimgqti`, `secdata`, `ssd`.

`super.bin` (4 GiB) and `userdata.bin` (22.9 GiB) are the meaningful payloads;
`userdata` is the FBEv2-encrypted volume, `super` holds the dynamic partitions.

### Useful artifacts recovered from this dump

- `recovery_a.bin` → embedded recovery DTBO (`sha256 cb2fdc60...`) that our
  build was missing.
- `recovery_a.bin` → the stock recovery kernel (`gd892af341eb5` #418), which
  differs from `boot_a`'s kernel.
- `boot_a.bin` / `recovery_a.bin` → confirm `prebuilt/kernel` corresponds to the
  **boot** kernel, not the recovery one.
- `rawprogram0.xml` + GPT → authoritative partition map for the device tree.
