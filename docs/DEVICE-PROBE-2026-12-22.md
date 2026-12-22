# 真机探测记录（2026-12-22，通过 SSH→macOS→adb）

> 设备：`6D73B0DF`（recovery 模式，v105）
> 通道：`ssh patchouli@100.73.45.106` → `/opt/homebrew/bin/adb`
> 工具编译：本地 Linux clang（aarch64 static），scp 到 mac `/tmp`，再 push 到设备

---

## 1. 已确证的事实（都是实测，非推测）

### 1.1 `ADDFB2` 的 ioctl 编号一直是错的

```
DRM_IOCTL_MODE_ADDFB   = DRM_IOWR(0xAE, struct drm_mode_fb_cmd)    // 24 字节
DRM_IOCTL_MODE_ADDFB2  = DRM_IOWR(0xB8, struct drm_mode_fb_cmd2)   // 84 字节
```

之前所有 addfb2 尝试都返回 `-22`，原因就是**用了 0xAE 的编号去传 84 字节结构**。
改正为 `0xc05440b8` 后：

```
DUMB_CREATE 1024x758 -> 0  pitch=4096  size=3104768  handle=1
MAP_DUMB    -> 0  fake_off=0x1002c4000
mmap        -> 0x71986fa000
ADDFB2 fmt=0x34324241(AB24) -> 0  fb_id=132     ← 成功！
```

**1024×758 的 AB24 framebuffer 可以被内核正常创建。**

### 1.2 尺寸检查的基准值就是 1024×758

`dumb_create(1024,758)` 的 `size = 3104768 = 1024×758×4`，与
`epdc_mmap` 日志的 `size: 0x2f6000`（=3104768）**完全一致**。
说明 `/dev/ebc` 的 `virt_buf_handwrite` 就是 1024×758×4 的缓冲。

### 1.3 外部进程无法 SetPlane（需要 DRM master）

```
SETPLANE 49 -> -22
SETPLANE 65 -> -22
SETPLANE 68 -> -22
SETPLANE 72 -> -22
```

recovery 是 pid 390，独占 DRM master。**所有 plane 操作必须在 recovery 进程内完成。**

### 1.4 当前 buffer_fd 状态

```
dmesg | grep -c "buffer_fd is -1"  = 17
dmesg | grep -c "ext_buf_sync_with_fb(): Accept" = 0
dmesg | grep -c "drm_epdc_update" = 0
```

`Accept!` 一次都没出现 = `mdp_fb_info_update` 从未成功执行过。

### 1.5 EPDC 内部像素格式

```
onyx_epdc_fb_probe(): allocated 16bit buf_index size[1556480],
                      8bit working_buffer size[778240]
onyx_epdc_fb_probe(): screen_size=0xBD800 (=776192=1024*758*1), pixel bits=8 bits
```

EPDC 内部按 **8bit 灰度**工作；32bpp→8bpp 转换在 `ext_buf_sync` 中，
而它要求 `buffer_fd != -1`。

---

## 2. 结论：必须让 recovery 内部提交 1024×758 的 plane

这条链已完全明确：

```
recovery 内:
  drmModeAddFB2(1024,758,AB24)        → fb_id（已验证可创建）
  drmModeSetPlane(49, 112, fb_id)     → 走 __sde_plane_atomic_update_epdc
      └ 尺寸检查: fb(1024x758) == panel(1024x758)  ✅ 通过
          └ msm_framebuffer_prepare_epdc
              └ mdp_fb_info_update  → buffer_fd / buffer_vaddr 被赋值
                  └ ext_buf_sync 不再报 -1，做 32bpp→8bpp 转换
                      └ 面板显示正确内容
```

**v105 已把波形链路打通**（`o_g_w` 出现、波形跑完），
现在只差**把提交用的 fb 从 301×769 换成 1024×758**。

---

## 3. 下一版（v106）要改的具体代码

`graphics_drm.cpp` 里目前用的是 `drm_create_surface(301,769)`（CRTC timing），
以及采纳的 waveform fb 129（也是 301×769）。要改为：

1. 用 `drmModeCreateDumbBuffer(1024, 758, 32)` + `drmModeAddFB2(AB24)` 建 fb
2. 在 `drm_flip` 里 `drmModeSetPlane(49, 112, fb1024, ..., 1024x758)`
3. 把 UI 内容（301×769）**缩放到 1024×758** 写进该 fb
4. 保持 v105 的 `0x700c` 参数（waveform=2, upd=1, flags=0x31000, marker++）

风险点：`drmModeSetPlane` 会**替换 plane 49 当前的扫描源**。若内核拒绝，
v105 的显示（虽然条纹）也会丢。所以 v106 要先在**同一进程内做一次不破坏现状的探测**：
先 AddFB2 1024×758，再 SetPlane；失败则立即回退到 v105 行为。

---

## 4. 工具

`/tmp/panelfb.c`（本地）→ `/tmp/panelfb`（mac）→ `/data/local/tmp/panelfb`（设备）

用法：`panelfb <w> <h> [fourcc-hex]`
输出：DUMB_CREATE / MAP_DUMB / mmap / ADDFB2 / SETPLANE 各自的返回值。
