# 重大突破：/dev/mdp_buffer_primary 是真·像素源（2026-12-22）

## 铁证（stock 系统实测）

```
$ su -c '/data/local/tmp/mdpbuf3'     # 往它 mmap 的缓冲写左右半黑半白，2s 内闪 8 次
mmap=481754353664                     # mmap 成功
done
→ 用户目视确认：屏幕左右闪黑白，明显变化
```

对比：往 `/dev/ebc` 的 mmap 写棋盘格 → 完全无变化。

**结论：`/dev/mdp_buffer_primary` 的 mmap 才是 EPDC 真正扫描的像素源，
`/dev/ebc` 不是。** 之前所有围绕 `/dev/ebc` 的工作方向都偏了。

## ioctl 0x7000 是「读」，16 字节结构

在 stock 上 sentinel 填充后调用 0x7000，内核写回：

```
0x7000 -> 0  fields: <vaddr_lo32>, 1024, 758, 1280
```

结构 `struct { u32 vaddr_lo; u32 w; u32 h; u32 stride; }`（16 字节）：
- `+0`  buffer vaddr（低 32 位；日志 `vaddr[0x91a57e51]` 可印证）
- `+4`  w = 1024
- `+8`  h = 758
- `+12` stride = 1280

其它两个 ioctl：
- `0x7001` = `GET_MDP_BUFFER_LOCK!`
- `0x7002` = `PUT_MDP_BUFFER_UNLOCK!`

`mdp_buffer_open()` → `mdp primary buffer opened!`
`mdp_buffer_mmap()` 日志报 w/h/stride/vaddr。

## 内核结构 = mdp_fb_primary (0x219fd70)

`mdp_buffer_*` 直接操作 `mdp_fb_primary`：
- `+0`  buffer_fd
- `+8`  buffer_vaddr   ← **这正是 onyx_epdc_ext_buf_sync_with_fb 的源**
- `+24` w   `+28` h   `+32` stride   `+40` buffer

`mdp_buffer_mmap` 把 w/h/stride/vaddr 报给用户，用户 mmap 到那块缓冲。

## recovery 下的差异

recovery（v118）里：
```
mdp_buffer_open(): mdp primary buffer opened!
mdp_buffer_mmap(): w[0] h[0] stride[0] vaddr[(null)]
mmap -> -11 (EAGAIN)
```
即 recovery 下 `mdp_fb_primary` 是**空的**（vendor 没初始化），mmap 失败。

stock 下：
```
mdp_buffer_mmap(): w[1024] h[758] stride[1280] vaddr[0x91a57e51]
mmap -> 成功
```

## 决定性推断

**stock 下是谁把 mdp_fb_primary 填起来的？** 唯一写者仍是
`mdp_fb_info_update`（0xd362e8），经 `msm_framebuffer_prepare_epdc`。
stock 有 composer 每帧走 prepare 路径，所以被填。

**recovery 要复用这条真路径，两条办法：**
1. 在 recovery 里也走一次 prepare_epdc —— 但需要 plane FB_ID 提交（老问题）
2. **内核补丁**：让 `mdp_fb_info_init` 后就提供一个可用的 8bpp 缓冲给
   mdp_fb_primary（malloc 一块 1024x758x1 或对齐缓冲，设 vaddr/w/h/stride），
   并让 ext_buf_sync 在 fd==-1 时仍用这个 vaddr。这样 `/dev/mdp_buffer_primary`
   在 recovery 里也能 mmap 成功，minui 直接写它即可。

## 下一步

重点研究 stock 上 `mdp_fb_primary` 被填充的完整路径（谁、何时、什么参数），
据此在 recovery 复现，或做内核补丁直接提供该缓冲。
先把 stride=1280 的像素格式搞清（8bpp + 256B 行对齐的可能性最大）。

---

## 补充实测（stock，2026-12-22 下午）

| 测试 | 结果 | 结论 |
|---|---|---|
| 左右半黑半白交替写（2s，8 次） | **屏幕左右闪黑白，明显** | mdp_buffer mmap 就是像素源 ✓ |
| 纯黑整屏写（加 0x7001 锁，2s） | **黑了一下又恢复原界面** | vendor(composer/SF) 持续重绘覆盖 |
| 8bpp stride1280 渐变 | 右侧黑块、不持久、非渐变 | 8bpp 格式不对 |
| 32bpp 全缓冲区写 | 见上两条 | 32bpp 方向对（黑/白可见） |

**结论**：
1. `/dev/mdp_buffer_primary` 的内容直接决定面板显示（stock 上被 vendor 覆盖所以不持久）
2. **recovery 里没有 vendor 覆盖，写它 = 直接显示**
3. recovery 唯一障碍：`mdp_fb_primary` 未初始化 → mmap `-11`
4. 一旦 mdp_fb_primary 被初始化（w/h/stride/vaddr 非空），mmap 成功即
   minui 可直接把 UI 写进去显示，**完全不碰 DRM plane，零崩溃风险**

## mdp_fb_info_update 的调用参数（反汇编 0xd2d2e4）

```
bl 0xd362e8   ; mdp_fb_info_update(idx=0, fd=[x19+24], vaddr=[obj+232], _, _, size=[x19+128])
```
vaddr 来自 `sub_674D98(plane,0)` 返回对象的 `+232`。这是 dma-buf 的 kernel vaddr。

## 内核补丁方案（下一步，最干净的真路径）

让 `mdp_fb_info_init`(0xd35f10) 在初始化后**主动分配一块 1024x758x4 的
vmalloc 缓冲**并填入 mdp_fb_primary：
- `+0`  buffer_fd = 一个合法值（或用 -1 但让 ext_buf_sync 跳过 fd 检查）
- `+8`  buffer_vaddr = vmalloc 地址
- `+24/28/32` = w=1024,h=758,stride=4096

这样 `/dev/mdp_buffer_primary` 的 mmap 立刻可用，minui 写它即显示。
不需要任何 DRM plane 操作，不碰 CRTC，不会触发 TWRP 崩溃。

风险：改内核 init 路径，需谨慎 + EDL 兜底。这块代码比尺寸检查补丁复杂，
需要在 init 函数里插入堆分配（空间可能不够，需 trampoline 或找现成的
vmalloc 调用点复用）。

---

## v125/v126 实测（recovery）

```
v126 SetPlane(65, fb 127 301x769) -> -22     # 时序/冲突，重试仍失败
v125 mdp_buffer: w=0 h=0 stride=0 vaddr=0xccb20020   # vaddr 有残留值但 w/h/stride=0
v125 mdp_buffer mmap -> -1                    # 因此 mmap 失败
```

**结论**：recovery 里 `mdp_fb_primary` 的 w/h/stride 恒为 0，SetPlane(65) 因
CRTC 状态冲突始终 -22（v109 那次成功是特定 fb/时序巧合，不可复现）。

`mdp_fb_info_init`(0xd35f10) 只写 `+0`(fd=-1)、`+80`、`+168` 等，
**从不写 `+8`(vaddr) `+24`(w) `+28`(h) `+32`(stride)**。这些字段只能由
`mdp_fb_info_update`（经 prepare_epdc）填。

## 若要继续，唯一确定可行的路

**内核补丁**：让 `mdp_fb_info_init` 结束后（或在 mdp_buffer_open 时）
直接为 `mdp_fb_primary` 提供 w/h/stride + 一块有效 vmalloc 缓冲的 vaddr。
这样 `/dev/mdp_buffer_primary` 的 mmap 立刻可用，minui 写它即显示，
完全不依赖 DRM plane。

代价/风险：需要在内核里插入 vmalloc 分配 + 字段赋值。init 函数
（0xd35f10）无空闲指令空间，需要：
1. 找一处有 `vmalloc` 调用的现成函数改造复用，或
2. 用 trampoline（把某段热补丁写入 BSS 空区跳转）
风险：错误 = 不启动，需 EDL。属于"不计成本"范畴内可做，但要专门的
内核补丁轮次，且需要极其谨慎的指令级编码验证。

## 当前状态

- v118：稳定可用基线（黑白、无崩溃），已长期验证
- 真路径已彻底搞清：`/dev/mdp_buffer_primary` 是像素源，只差 recovery 里
  把 mdp_fb_primary 填起来
