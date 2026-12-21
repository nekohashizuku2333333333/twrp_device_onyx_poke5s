# v105 真机结果分析与条纹根因（2026-12-22）

> 数据来源：`original/dmesg6.log`、`original/recovery6.log`（v105 刷入后实测）
> 现象：**出现大量不正常的诡异条纹；多次在全屏白色上进行黑色刷新；触摸有反应、产生多次刷新**

---

## 1. v105 确实取得的进展（必须承认的部分）

| 项 | 证据 | 判定 |
| --- | --- | --- |
| 版本正确 | `drm: POKEFIX-drm-select-v105` | ✅ |
| EPDC 提交被接受 | `frame EPDC update plane 49 marker 1 1024x758 -> 0` | ✅ |
| **波形 LUT 真的装载了** | `o_g_w(): vmalloc wf_lut[2] = part[...] full[...]` | ✅ **首次出现** |
| **波形真的跑完一轮** | `o_e_f_w_u_c(): Waiting for update marker magic[2] complete ...` → `o_e_f_w_u_c(): end` | ✅ |
| 触摸触发多次刷新 | 51s 后 magic[12..18] 连续 4 次完整周期 | ✅ |
| flags 被接受 | `flags = 0x31000` 内核日志原样回显 | ✅ |

**结论：v105 的 `waveform=2 / update_mode=1 / flags=0x31000 / marker 递增` 这一组参数是对的。
面板确实被驱动了 —— 这正是"有画面但画面错乱"而不是"完全黑屏"的原因。**

## 2. 条纹的根因（已用反汇编 + 日志闭死）

### 2.1 EPDC 内部的像素格式是 8bit 灰度，不是 32bit RGBA

内核日志（`onyx_epdc_fb_probe`）：

```
allocated 16bit buf_index[...] size[1556480], 8bit working_buffer[...] size[778240]
videomemory=..., screen_size=0xBD800 (=776192=1024*758*1), dpyw=1024, dpyh=758, pixel bits=8 bits
```

- `screen_size = 776192` = **1024 × 758 × 1 字节**
- `pixel bits = 8`
- 还有 16bit 的 `buf_index`（1556480 ≈ 1024×758×2）

**EPDC 要的是每像素 1 字节的灰度值，不是 4 字节的 ARGB8888。**

### 2.2 我们的 fb 是 32bpp

```
create framebuffer: ... (301x769@AB24) pixel_format[875708993][0] stride[1204]
```

- `AB24` = ARGB8888，每像素 4 字节
- stride 1204 = 301 × 4

### 2.3 32bpp → 8bpp 的转换是唯一通道，而它被跳过了

反汇编确认的调用链：

```
epdc_task_new (0x547448)            ← EPDC 内核线程，每帧主动跑
  └─ onyx_epdc_ext_buf_sync_with_fb (0xd36730)
       ├─ if (dword_219FD70 == -1)  → 打印 "buffer_fd is -1!!!" 并 **直接 return**
       └─ else:
            sub_53EAC0(qword_219FD78 /*buffer_vaddr*/, ebc_map, w, h, stride)
            sub_53E900(qword_219FD78, ...)
```

- `sub_53EAC0` (`0x53eac0`) 做的是**逐行拷贝**：`*(a2 + off) = *(a1 + off)`，
  把 `buffer_vaddr`（32bpp 源）按 stride 拷进目标，并做灰度压缩
- **`dword_219FD70`（buffer_fd）== -1 时，整个函数直接 return，一次转换都不做**

日志实测：整场 boot 里 `buffer_fd is -1` 出现 **9 次**，全部紧跟每次 `0x700c` 之后。

### 2.4 为什么 buffer_fd 一直是 -1（已定位到具体指令）

`mdp_fb_info_update`（`0xd362e8`）是 `buffer_fd`/`buffer_vaddr` 的**唯一写者**。
它由 `msm_framebuffer_prepare_epdc`（`0xd2d000`）调用，而后者有两个入口：

**入口 A：`__sde_plane_prepare_fb`** — 需要 plane 的 `FB_ID` 进原子提交
**入口 B：`__sde_plane_atomic_update`（`0xcc05d8`）的 EPDC 分支** — 见下

入口 B 的完整门槛（反汇编 `0xcc062c`–`0xcc069c`）：

```asm
cc062c: ldrb w8, [x20, #80]     ; atomic_state->drm_update
cc0630: cbnz w8, 0xcc0648       ; 非0 -> 进 EPDC 分支
cc0634: ldrb w8, [x19, #1288]   ; plane->is_dummy
cc0638: cbnz w8, 0xcc0648
cc063c: ldrb w8, [x22+5129]     ; kms->drm_close
cc0644: cbz w8, 0xcc0720        ; 都不满足 -> 跳过

; —— 进入 0xcc0648 后 ——
cc0648: ldr x24, [x23, #16]     ; framebuffer 对象
cc0688: ldr w8, [x27, #4960]    ; 面板宽
cc068c: cmp w21, w8             ; w21 = fb 宽（301）
cc0690: b.ne 0xcc08e4           ; ❗不等 -> 报 "error! drm_plane_state ... width[%d] height[%d]"
cc0694: ldr w8, [x27, #4964]    ; 面板高
cc0698: cmp w20, w8             ; w20 = fb 高（769）
cc069c: b.ne 0xcc08e4
cc06ac: bl 0xd36448             ; ← mdp_fb_info_update 路径
```

**我们的 fb 是 301×769。** 如果 `[kms+4960/4964]` 不是 301×769，就会跳到 `0xcc08e4`
打印尺寸错误并放弃，`buffer_fd` 永远是 -1。

> ⚠ 这一条**还没有在真机上确认** `[kms+4960/4964]` 的实际值。
> 但 stock 用的是同样的 301×769 fb 且显示正常，说明 stock 路径下这个检查要么通过，
> 要么根本没走到这个分支（stock 由 composer 通过另一条路径登记 buffer_fd）。

### 2.5 那为什么"有画面"？

因为 `/dev/ebc` 的 mmap 我们**写对了位置和大小**：

```
epdc_mmap(): [virt_buf_handwrite] [system ion] vma start: 0x7c42934000, size: 0x2f6000
drm: /dev/ebc fd 3 mapped 3104768 bytes (1024x758) at 0x7c42934000
```

- 0x2f6000 = 3104768 = 1024×758×4，**地址和大小完全匹配**
- 但它的名字是 **`virt_buf_handwrite`（手写缓冲）**，不是扫描源缓冲

EPDC 拿它当 **32bpp** 缓冲去逐像素取灰度（低字节或按某种打包），
和真实布局不一致 → **条纹**。

## 3. 三个关键结论（用于下一步决策）

1. **波形链路已通**：`o_g_w` + `o_e_f_w_u_c ... end` 证明 panel 被真实驱动。
   不再需要继续调 waveform/flags/marker 参数。
2. **像素格式错配是条纹的直接原因**：EPDC 内部 8bpp 灰度，我们喂 32bpp。
3. **`buffer_fd` 是唯一的自动转换通道**：它有效时 `ext_buf_sync` 会把
   `buffer_vaddr` 的 32bpp 正确转成 8bpp 灰度并送入 EPDC。它无效时，
   无论我们往 mmap 写什么，都不会被正确转换。

## 4. 下一步的三条可选路线

### 路线 A：让 `buffer_fd` 被登记（正向解决，最彻底）

- 需要 `mdp_fb_info_update` 被调用一次
- 入口 B 的关键是**尺寸检查**：把提交用的 plane fb 做成内核认为「面板尺寸」的尺寸
- 待确认：`[kms+0x4960/0x4964]` 到底是 301×769 还是 1024×758
  - 方法：在 recovery 里加一行，读取该地址并打印（需 kallsyms + 内核任意读，较难）
  - 或：直接试 **304×768**（stock 的 submit plane 尺寸）和 **1024×758** 各提交一次，
    看 `buffer_fd is -1` 是否消失

### 路线 B：直接把 8bpp 灰度写进正确的缓冲（绕过 buffer_fd）

- 已确认 mmap 是 `virt_buf_handwrite`，**不是** EPDC 的 8bit `working_buffer`
- 需要找到 `working_buffer`（`buf_gray_p`）是否能被 mmap 或通过其它 ioctl 访问
- 若无用户态通道，此路不通

### 路线 C：走 vendor composer（最省心，但要搬库）

- stock 上 composer 通过 `libsdedrm` 的 `SetEpdcUpdParmsAddr` 完成登记
- palma2pro 的结论也是「必须参与 DRM 原子提交的一方来做」
- 代价：要把 composer + 依赖搬进 recovery ramdisk 并起服务

## 5. 立即可做的验证（不需要重新逆向）

1. 打开内核 EPDC 全流程日志，看 `update to wb` / `44444 add lut` 是否出现：
   ```bash
   # 内核有 set_debug_level 和 mdp_buffer_debug_level 模块参数
   ls /sys/module/*/parameters/ | grep -iE "debug"
   echo 0xf > /sys/module/msm_drm/parameters/...   # 视实际参数名
   dmesg -C; <触发一次刷新>; dmesg | grep -E "update to wb|44444|33333|buf_gray"
   ```
2. 试 `drmModeAddFB2` 用 **1024×758** 建 fb，再提交 plane 49/65，
   看 `buffer_fd is -1` 是否消失（路线 A 的最小实验）。
