# 真路径的关键发现（2026-12-22 续）

## 1. `/dev/mdp_buffer_primary` —— 之前完全漏掉的显示通道

设备实测（stock 系统上 `ls /dev`）：

```
crw-------  1 root root   10, 54   ebc
crw-------  1 root root   10, 60   mdp_buffer_primary
drwx------ (权限受限)              onyx/
```

内核里有一整套 `mdp_buffer_*` 字符设备接口：

| 符号 | 说明 |
|---|---|
| `mdp_buffer_open` / `mdp_buffer_ioctl` / `mdp_buffer_mmap` | 完整 fops |
| `GET_MDP_BUFFER_LOCK!` / `PUT_MDP_BUFFER_UNLOCK!` | ioctl 命令 |
| `onyx_epdc_mdp_buffer_malloc` / `_free` | 缓冲分配 |
| `mdp_fb_primary.mdp_buffer_mutex` | 每 primary 一把锁 |
| `sysfs group primary mdp_buffer_group` | sysfs 属性 |
| `mdp_buffer_debug_level` | 调试级别（`set mdp_buffer_debug_level[0x%x]`）|
| `mdp_buffer_primary` | 全局/设备名 |

**这才是 vendor 真正给 EPDC 喂像素的用户态通道**，比 `/dev/ebc`
（`virt_buf_handwrite` 手写缓冲）更接近显示源。之前一直围绕
`/dev/ebc` 打转，方向偏了。

stock 上使用它的进程：
```
system 672 vendor.qti.hardware.display.composer-service
root   703 surfaceflinger
```
—— 正是 composer + SF。

## 2. `ext_buf_sync` 的精确补丁点（已反汇编）

`onyx_epdc_ext_buf_sync_with_fb` (0xd36730)：

```
d367ac: ldr  w8, [x24, #3440]   ; buffer_fd
d367b4: cmn  w8, #0x1           ; == -1 ?
d367b8: b.eq 0xd36870           ; 是 -> 跳过转换
d367bc: ldr  x0, [x24, #8]      ; 源 = buffer_vaddr
d367c0: mov  x1, x23            ; 目标 = buf_gray_p
d367c4: ldr  w4, [x24, #32]     ; stride
d367d0: bl   0x53eac0           ; 转换拷贝
```

**不能简单 NOP 掉 d367b8**：`mdp_fb_info_init`(0xd35f10) 只把
`buffer_fd=-1`（`str [x19]`），**从不初始化 `buffer_vaddr`（+8）**，
BSS 为 NULL。NOP 后会用 NULL 源 → 崩溃。

## 3. SetPlane(65) 的死结（多版实测）

| 版本 | 做法 | buffer_fd | TWRP |
|---|---|---|---|
| v109 | SetPlane(65,新建fb301) 每次 init | 0 | 22 次重启 |
| v122 | SetPlane(65)+立即解绑 | 0 | 1530 次重启 |
| v123 | 文件标志跨进程只做一次 | 0（但首次 -22）| 27 次重启 |

**结论**：SetPlane(65) 成功注册 buffer_fd 的副作用 = 把 CRTC 112 的
primary 从 vendor 的 plane 49 抢到 plane 65，**必然破坏 vendor EPDC 扫描
链路**，TWRP 随后无法工作。解绑/一次性都无法避免——因为破坏在 SetPlane
成功那一刻就造成。

这解释了 palma2pro 为什么最终走 **composer** 而不是直接 SetPlane：
只有 composer 能在**它自己的正常帧提交**里顺带设 EPDC 属性，不改变已有的
plane→CRTC 绑定。

## 4. 完整的 vendor 依赖已在本地

`.build/vendfull/` 是 stock vendor 分区完整转储，含：
- `bin/hw/vendor.qti.hardware.display.composer-service`
- `etc/init/vendor.qti.hardware.display.composer-service.rc`
- `etc/vintf/manifest/vendor.qti.hardware.display.composer-service.xml`
- `lib64/libsdedrm.so`（含 `SetEpdcUpdParmsAddr`/`SetEpdcUpdCnt`）
- composer HAL 的全套依赖（30+ 库）

composer 直接 NEEDED：libsdmcore/libqservice/libqdutils/libgrallocutils/
libui/libEGL/libGLESv2/vendor.qti.hardware.display.composer@3.0/
android.hardware.graphics.composer@2.1~2.4 等。

## 5. 真路径的最可行实现（下一步）

**在 recovery 里启动 stock composer-service**，让它像 stock 一样：
1. 打开 `/dev/mdp_buffer_primary` 和 `/dev/dri/card0`
2. 建立 plane→CRTC 绑定并每帧提交
3. 我方（minui 或一个 shim）在它的 atomic commit 里注入 EPDC 属性
   （palma2pro epdcshim 的做法），或让 minui 直接把 UI 画进 composer 的 buffer

代价：要把 30+ 库 + composer + VINTF manifest 打进 ramdisk，并起
hwservicemanager/servicemanager，工程量较大但**是 stock 已验证的唯一路径**。

风险更低的替代：内核补丁让 `mdp_fb_info_init` 之外再提供一个
`buffer_vaddr` 的合法来源（例如让 ext_buf_sync 在 fd==-1 时改用当前
plane 49 的 fb vaddr），但这需要在内核里从 plane 状态取 vaddr，改动更深。

## 6. 当前基线

**v118**：稳定（1 次启动、无重启循环、刷新正常、黑白显示）。已刷回设备。
