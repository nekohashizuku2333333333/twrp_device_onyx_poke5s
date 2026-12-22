# v106–v115 真机实验：EPDC 刷新机制彻底澄清（2026-12-22）

> 全部结论来自 device 6D73B0DF 实测 + 内核反汇编，非推测。

## 1. 最终机制（已闭死）

```
UI 合成 → DRM framebuffer (plane 49 扫描，301x769)
   ↓ 需要 buffer_fd 有效
onyx_epdc_ext_buf_sync_with_fb()
   ↓ sub_53EAC0(buffer_vaddr, ...) 逐行拷贝 + 灰度转换
EPDC 内部 8bit 灰度 buf_gray (1024x758)
   ↓ waveform
面板
```

**关键事实**：
- `/dev/ebc` 的 mmap 是 `virt_buf_handwrite`（日志实测），**不是显示源**
- 向 mmap 写内容，在 `buffer_fd == -1` 时**完全无效**（棋盘格测试：写满 64px 黑白棋盘，屏幕无任何棋盘出现）
- 唯一显示路径是 `ext_buf_sync`，它要求 `buffer_fd != -1`

## 2. buffer_fd 的唯一来源（反汇编确认）

`mdp_fb_info_update(0xd362e8)` 是唯一写者，写入：
```
str w24, [x25]        ; buffer_fd   = 参数 w1
str x22, [x25, #40]   ; buffer_vaddr= 参数 x2
str x21, [x25, #8]    ; handle      = 参数 x3
str w20, [x25, #32]   ; size        = 参数 w6
```
x25 = mdp_fb_primary (0x219fd70)。参数来自 `msm_framebuffer_prepare_epdc`。

两个入口：
- `__sde_plane_prepare_fb`（0xcc4e24）：plane 的 FB_ID 进原子提交
- `__sde_plane_atomic_update` EPDC 分支（0xcc05d8）：`atomic_state->drm_update != 0` 且 **fb 尺寸 == 面板尺寸**

尺寸检查（0xcc0688-0xcc069c）：
```
ldr w8,[x27,#4960]; cmp w21,w8; b.ne error   ; fb_w vs panel_w
ldr w8,[x27,#4964]; cmp w20,w8; b.ne error   ; fb_h vs panel_h
```

## 3. 各版本实测结果（重要！）

| 版本 | fb | SetPlane | buffer_fd | TWRP | 屏幕 |
|---|---|---|---|---|---|
| v105 | 301x769 | 无 | -1(5次) | 正常 | 条纹 |
| v106 | 1024x758 | plane49 -7 | -1 | 正常 | 无条纹，**黑白无内容** |
| v109/v115 | 301x769 | **plane65 -> 0** | **0 次!** | **卡死**（wait 阶段） | 白屏 |
| v111 | 1024x758 | 无 | -1(9次) | 正常 | 黑白无内容 |

**核心矛盾**：
- plane 65 的 SetPlane 能让 buffer_fd 归零（成功），但会让 TWRP 卡在启动 wait 阶段
- 不 SetPlane（v106/v111）TWRP 正常，但 buffer_fd=-1，面板永不更新

## 4. 已验证的错误方向（勿重试）

1. **写 /dev/ebc mmap**：v106-v111 都试过，buffer_fd=-1 时完全无效（棋盘格铁证）
2. **2048/301 尺寸组合**：SDE pipe 不支持缩放（`pipe doesn't support scaling`），src/dst 必须同尺寸
3. **SetPlane(49)**：plane 49 是内核私有，不可编程（-7/-22）
4. **SetPlane(65) 且释放**：v115 试过，仍卡死
5. **1024x758 fb 提交 plane 65**：-7（CRTC mode 是 301x769，尺寸必须匹配）

## 5. 剩余唯一可行方向

**必须让 buffer_fd 有效，同时不改变 CRTC 112 的 plane 49 扫描**。

可能的实现：
- **A. DRM atomic commit 带 connector + plane 65 + EPDC 属性**：让 drm_update=1
  走 atomic_update 的 EPDC 分支（不是 SetPlane）。需要 plane 65 的 FB_ID
  进 atomic request，且 fb 尺寸 = 面板尺寸。palma2pro 的 epdcshim 就是这个思路
  （LD_PRELOAD 注入到 composer 的 atomic commit）。
- **B. 在 recovery 内独立发起一次 atomic commit**（不 SetPlane），只设
  plane 65 的 FB_ID + CRTC_ID + EPDC_UPDATE_PARMS_ADDR/CNT，让内核走 EPDC 分支。
  之前 v101 试过 ATOMIC(plane65) 得到 -7，但那是在没设 CRTC mode 的情况下；
  现在 mode 已由 vendor 建好，值得重试。

## 6. 当前基线

**v111**：`POKEFIX-drm-select-v111` — 能启动、有刷新、无条纹、黑白可见，
buffer_fd=-1。这是最稳定的可用基线。

## 7. 关键教训

- 不要用 `ret==0` 判断显示成功（v109 的 SetPlane 返回 0 但 TWRP 卡死）
- 卡死判断：`mdss_fb_epdc` 的 D 状态在健康状态下也存在，**不是**死锁指标
- 真正的卡死指标：recovery.log 停在同一行不前 + pid 反复变化（重启循环）
