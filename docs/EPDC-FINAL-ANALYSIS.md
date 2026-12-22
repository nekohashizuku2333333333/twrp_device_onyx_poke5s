# EPDC 死结的最终定位（2026-12-22，真机验证）

## 铁证链（全部 device 实测）

1. **fb 129 = 301x769 pitch 1204** —— 这是 plane 49 实际扫描的内核 waveform fb（`getfb` 实测）
2. **fb 127 = 1024x758 pitch 4096** —— 我们 v111 画的缓冲（没被扫描）
3. **画到 fb 129（v118 adopt）→ 屏幕仍只有黑白** —— 说明平面扫描 32bpp 数据不等于显示
4. **棋盘格写 /dev/ebc mmap → 屏幕无任何棋盘** —— mmap 不是显示源
5. **`buffer_fd is -1` 时 `ext_buf_sync` 直接 return** —— 反汇编 + dmesg 双证

## 完整数据流（唯一真实路径）

```
draw_buf (UI)  --memcpy-->  fb 129 (301x769 32bpp, plane 49 扫描)
                                  ↓ 但 EPDC 不直接显示 32bpp
                        onyx_epdc_ext_buf_sync_with_fb()
                                  ↓ 要求 buffer_fd != -1（当前 = -1，跳过！）
                        EPDC 内部 8bit buf_gray (1024x758)
                                  ↓ waveform (0x700c 触发，已成功)
                        面板
```

**死结**：`buffer_fd` 是这条链的开关，而它唯一的写入路径
`mdp_fb_info_update` 只能经 `prepare_epdc` 触发，后者要求：
- plane 的 FB_ID 进原子提交（fb_change），或
- atomic_update 的 EPDC 分支（drm_update=1 且 fb 尺寸==面板尺寸）

## 已穷尽的所有触发方式

| 方式 | 结果 | 原因 |
|---|---|---|
| SetPlane(49) | -7/-22 | plane 49 内核私有，不可枚举 |
| SetPlane(65) 301x769 | **-> 0，buffer_fd 归零** | 但抢走 vendor 扫描路径，TWRP 启动卡死 |
| SetPlane(65) 后释放 | 仍卡死 | EPDC 线程已受影响 |
| atomic(65, FB_ID+CRTC_ID) | -22 | 第二 primary，pstate 冲突 |
| atomic(65, 仅 EPDC 属性) | -> 0 无效 | plane 65 未被扫描 |
| atomic(49, EPDC 属性) | -> 0 无效 | plane 49 不在 request |
| 1024x758 fb 提交 | -7 | CRTC mode 301x769，不能缩放 |
| /dev/ebc mmap 写入 | 完全无效 | 不是显示源 |

## 与 palma2pro 的对照

palma2pro（SM7225 同族）最终**成功**用 `epdcshim.c` LD_PRELOAD 到 **composer**，
在 composer 自己的 atomic commit 里给**它已放入 request 的 plane** 注入
`EPDC_UPDATE_PARMS_ADDR/CNT`。关键差异：
- 他们有 composer 每帧正常提交 plane（含全屏 plane），shim 只补属性
- 我们 recovery 没有 composer；vendor EPDC 线程独占 plane 49，且 buffer_fd=-1

palma2pro 明确说 `/dev/ebc` 的 userspace push 路径（0x7000）三次 hang，
init 序列无效，**唯一路径是 composer 的 atomic 提交**。这与我们的结论一致。

## 剩余可行的两条路

### 路线 A：恢复 vendor 的 composer 参与（最贴近 palma2pro 成功路径）
- 在 recovery 里启动 `vendor.qti.hardware.display.composer-service`
- 把 epdcshim 的等价逻辑（给 composer 提交的 plane 注入 EPDC 属性）做进去
- 但 recovery 无 SurfaceFlinger，composer 能否独立建最早的 plane 提交未知

### 路线 B：内核补丁（palma2pro Option B）
- 修改 `__sde_plane_atomic_update_epdc`：当 `cnt == 0` 时用全屏矩形
- 或直接让 `ext_buf_sync` 在 buffer_fd==-1 时用 fb 129 的 vaddr
- 需要 trampoline（patch 点无空隙），风险高（错误=不启动，需 EDL 恢复）
- 但这是"任何 userspace 都能工作"的通用解

## 当前最佳可用基线

**v118**：`POKEFIX-drm-select-v118` — 画到真实扫描的 fb 129，TWRP 正常，
有刷新、无条纹、无崩溃（但 buffer_fd=-1 导致仍是黑白）。

**v111** 也是安全基线（画 1024x758 fb）。两者显示效果相同（黑白），
v118 在架构上更正确（画到被扫描的缓冲）。
