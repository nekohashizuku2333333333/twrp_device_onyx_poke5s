# 内核补丁：去掉 EPDC 面板尺寸门（palma2pro Option B）

## 为什么需要

Poke5S 的显示链有一个死结（详见 `docs/EPDC-FINAL-ANALYSIS.md`）：

```
DRM framebuffer (plane 49 扫描)
   ↓ 必须 buffer_fd != -1
onyx_epdc_ext_buf_sync_with_fb()  ← 唯一把 32bpp 转 8bit 喂给面板的地方
   ↓
EPDC 内部 buf_gray → 面板
```

`buffer_fd` 的唯一写入者 `mdp_fb_info_update()` 只能经
`msm_framebuffer_prepare_epdc()` 触发，后者的两个入口都有前置检查：

1. `__sde_plane_prepare_fb`：要求 plane FB_ID 进原子提交
2. `__sde_plane_atomic_update` 的 EPDC 分支：要求 `drm_update != 0` **且
   fb 尺寸 == 面板尺寸**

第 2 个入口的尺寸检查位于 `0xcc0688-0xcc069c`：

```
cc0688: ldr  w8, [x27, #0x1360]   ; 面板宽
cc068c: cmp  w21, w8             ; fb 宽
cc0690: b.ne 0xcc08e4            ; 不等 -> 报错丢弃   <-- NOP
cc0694: ldr  w8, [x27, #0x1364]   ; 面板高
cc0698: cmp  w20, w8             ; fb 高
cc069c: b.ne 0xcc08e4            ; 不等 -> 报错丢弃   <-- NOP
```

recovery 里所有可编程的 plane（65/68/72）尺寸都与面板不一致（面板 1024x758，
CRTC mode 301x769），所以这条检查永远挡着；而唯一尺寸对得上的 plane 49
又是内核私有、无法编程。**NOP 掉这两条 b.ne 后，任意尺寸的 fb 都能通过，
`mdp_fb_info_update` 得以执行，`buffer_fd` 生效。**

## 怎么打

```bash
# 1. 备份（prebuilt/kernel.bak 已在仓库，被 .gitignore 排除）
cp prebuilt/kernel prebuilt/kernel.bak

# 2. 打补丁（脚本支持 gzip 与裸 Image，自动处理）
./patches/kernel-epdc-size-check.py prebuilt/kernel.bak prebuilt/kernel

# 3. 验证：解压后应只有 2 处 4 字节差异
gunzip -c prebuilt/kernel.bak > /tmp/a
gunzip -c prebuilt/kernel     > /tmp/b
cmp -l /tmp/a /tmp/b          # 应恰好 8 行，偏移 13371025..13371040
```

## 补丁内容

| 虚拟地址 | 原始 | 改为 | 含义 |
|---|---|---|---|
| `0xcc0690` | `0x540012a1` | `0xd503201f` | `b.ne` → `nop`（宽检查）|
| `0xcc069c` | `0x54001241` | `0xd503201f` | `b.ne` → `nop`（高检查）|

Image 无重定位偏移，**文件偏移 == 虚拟地址**。

## 风险

**这是 boot 内核**。补丁错误 = 设备不启动，只能 EDL 9008 救援：
```
sudo -n tools/sahara_up <usb-node> qcs2290.elf
```
所以：一定先备份；打完必须 `gunzip | cmp` 校验只有 8 字节差；
刷入后若黑屏不启动，立即 EDL 回滚原 `prebuilt/kernel.bak`。

## 回滚

```bash
cp prebuilt/kernel.bak prebuilt/kernel
./build-orangefox.sh
# 刷入
```

或直接从 `original/` 里的分区转储恢复 boot/recovery 分区。
