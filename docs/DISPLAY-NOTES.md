# 显示链技术参考（EPDC / msm_drm）

> 配套 `docs/HANDOFF.md` 使用。这里只记录**已实测确认**的细节，供快速查阅，
> 不重复 HANDOFF 的进度叙述。

---

## 1. 为什么不能走 fbdev

内核没有 `CONFIG_FB`/fbdev 兼容层：`/sys/class/graphics/` 为空，
`/dev/graphics/fb0` 不存在。所有输出只能走 DRM（`/dev/dri/card0`）。

## 2. 为什么不能只用 `/dev/ebc`

`/dev/ebc` 是 misc 设备（10:54，0600 root）。它提供：

- 一块 **1024x758x4 = 3104768 字节** 的 mmap 缓冲
- 一组私有 ioctl 用来提交「更新区域 + 波形模式」

但实测（stock 上 `buffer_fd` 有效的情况下）**只往 mmap 写像素，屏幕不变**。
说明 mmap 不是面板扫描源，真正的像素来自 CRTC 上 plane 扫描的 DRM framebuffer。
`/dev/ebc` 的角色是「告诉波形引擎：去同步那块 fb 的哪个区域，用哪个波形跑」。

## 3. `/dev/ebc` 命令表（实测安全子集）

| 命令 | 名称 | 参数 |
| --- | --- | --- |
| `0x700c` | SET_EBC_SEND_UPDATE | **40 字节**描述符指针 |
| `0x701d` | 跑波形 | NULL |
| `0x7010` | 等全部更新完成 | NULL |
| `0x7008` | submit | int* |
| `0x7009` | 读 updater index | int* |

**禁用**：`0x7000`、`0x7001`、`0x7003` → 直接 9008。

### 40 字节描述符布局（`0x700c`）

```c
struct epdc_update_desc {
    int32_t  x, y, w, h;      // 更新区域
    int32_t  waveform;        // 波形模式：4=glr16, 5=gld16, 2=gc16
    int32_t  update_mode;
    uint32_t marker;          // 每次递增，避免被当成重复更新
    int32_t  interval;
    int32_t  flags;
    int32_t  pad;
};
```

内核日志格式可自检：
`SET_EBC_SEND_UPDATE -- magic[%d] [x=%d y=%d w=%d h=%d]!flags = 0x%x!`

## 4. plane 属性的两种形态

同一个 EPDC plane，在不同枚举方式下看到的东西完全不同：

| 枚举方式 | 可见 plane | 是否带 FB_ID/CRTC_ID |
| --- | --- | --- |
| 不开 `UNIVERSAL_PLANES` | 68, 72 | 否 |
| 开 `UNIVERSAL_PLANES` + `ATOMIC` | 65, 68, 72 | 65 有；68/72 无 |
| 直接 `GetPlane(49)` | 49 | 否（且不在 RES 列表里）|

EPDC 更新属性 `EPDC_UPDATE_PARMS_ADDR` / `EPDC_UPDATE_CNT`：
- 对象 id 是 **63 / 64**
- 在 plane 的属性数组里下标是 **13 / 14**（65）或 **14 / 15**（68/72）
- 内核 `_sde_plane_set_epdc_upd` 的 `case 33/34` 是**内部 case 编号**，
  与上面两个数字都不是一回事，别混淆

## 5. 原子提交的必要条件（已实测）

一次**能通过校验**的 plane FB 提交，需要同时满足：

1. `drmSetClientCap(DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1)`
2. `drmSetClientCap(DRM_CLIENT_CAP_ATOMIC, 1)`
3. （若提交里带 CRTC 状态）CRTC ROI 与 connector ROI **同时设置**（可都为 0）
4. plane 的 `plane+1952`（旋转/CSC 资源块）已被内核初始化 ← **当前缺这个**

第 4 条不满足时，`sde_plane_rot_atomic_check` 直接返回 `-7`，且**不打印任何 dmesg**，
这是排查时最容易误判的地方。

## 6. 显存几何

| 用途 | 尺寸 | pitch | 字节 |
| --- | --- | --- | --- |
| EPDC 扫描/回读（`/dev/ebc`）| 1024 x 758 | 4096 | 3104768 |
| CRTC 112 主 fb（panel 301x769）| 301 x 769 | 1204 | 925876 |
| CRTC 75 / plane 65 提交 fb | 304 x 768 | 1216 | 933888 |

> pitch 必须和内核期望一致，否则 `plane %u expected pitch %u, fb %u`。
> 打包 pitch（`width*4`）在 301 宽时是 1204，不要用 dumb buffer 默认的 1280。

## 7. 常用排查命令

```bash
# 拓扑（最有用）
/data/local/tmp/stockdump

# 某个对象的全部属性
/data/local/tmp/drmprops2          # 内置 dump(29/46/49/65/75/112)

# 内核符号真实地址
echo 0 > /proc/sys/kernel/kptr_restrict
grep -E "mdp_fb_info|prepare_epdc|drm_epdc_update" /proc/kallsyms

# 显示相关内核日志
dmesg | grep -iE "epdc|buffer_fd|ext_buf_sync|sde error|dsi"

# 面板状态
for c in /sys/class/drm/card0-*; do
  echo "$(basename $c): $(cat $c/status) / $(cat $c/modes)"
done
```

## 8. 调试开关（msm_drm 模块参数）

```bash
echo Y > /sys/module/msm_drm/parameters/dumpstate
echo Y > /sys/module/msm_drm/parameters/reglog
# 这两个打开后 dmesg 会明显变多，排查完记得关掉
echo N > /sys/module/msm_drm/parameters/dumpstate
echo N > /sys/module/msm_drm/parameters/reglog
```

> 注意：本机内核 **没有开启 ftrace function tracer / kprobe**
> （`available_tracers` 只有 `nop`，无 `kprobe_events`），
> 所以无法用 ftrace 追函数调用，只能靠 dmesg 日志 + 反汇编。
