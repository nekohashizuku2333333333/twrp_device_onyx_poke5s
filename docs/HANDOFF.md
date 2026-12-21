# Poke5S OrangeFox — 接手说明 / 剩余工作

> 本文档用于把当前工程状态完整交接出去：已经改了什么、为什么这样改、现在还差什么、
> 以及怎么在另一台机器上从零把环境搭起来继续做。
>
> 当前代码版本标记：`POKEFIX-drm-select-v105`（见 patch 内的 `printf`，构建后
> 会出现在 `/tmp/recovery.log`）。

---

## 0. 一句话现状

| 项目 | 状态 |
| --- | --- |
| 设备树 / 内核 / DTBO / fstab / 分区表 | 已跑通，能出镜像、能刷入、能进 recovery |
| DSI / CRTC / encoder / connector 拓扑 | **已与出厂一致**，面板可正常扫描（vblank 正常） |
| E-ink 面板出图（可见的 recovery UI） | **未达成**，卡在 `buffer_fd` 登记 |
| `/data` FBEv2 解密 | **未达成**，缺 keymaster/qseecom 链路打通 |
| 9008（EDL）救援 | 可用，见 §6 |

结论：**构建链完全可用，显示链最后一步和加密链各差一个环节。** 下面按这两条主线
展开。

---

## 1. 设备与硬件事实

- 机型：Onyx BOOX Poke5S
- SoC：Qualcomm Bengal / SM6115（scuba），AArch64
- 内核：`4.19.157-perf-g833f7eb11325-dirty`
- 显示：`onyx_epdc_fb`（Onyx 私有 EPDC 驱动）+ `msm_drm`（高通 SDE）
- 墨水屏：EDPC 扫描缓冲固定 **1024 x 758 x 4B = 3104768 字节**
  - 注意区分三个数（容易混）：
    - **1072×1448**：面板物理像素（宣传规格，README 顶部写的就是这个）
    - **301×769**：CRTC 112 当前跑的 DRM mode（DPI 缩放后的逻辑分辨率）
    - **1024×758**：EPDC 内部扫描/回读缓冲尺寸（`/dev/ebc` mmap 必须是这个）
- 加密：FBEv2，`aes-256-xts:aes-256-cts:v2+emmc_optimized+wrappedkey_v0`
  - `/data` → `mmcblk0p77`
  - `/metadata` → `mmcblk0p41`
  - keymaster 走 `qseecom`（TEE）

### 1.1 DRM 对象编号（本机固定）

| 对象 | 已确认编号 | 说明 |
| --- | --- | --- |
| EPDC 主 plane | 49 (`plane-0`) | **不出现在 `GETPLANE_RES`**，内核私有 |
| EPDC 提交 plane | 65 | 原子提交时可见，legacy 枚举时不可见 |
| EPDC 更新 plane | 68 / 72 | `GETPLANE_RES` 恒可见 |
| EPDC CRTC | 112 (`crtc-1`) | 真正驱动 DSI-2 |
| Dummy CRTC | 75 (`crtc-0`) | 出厂时挂 plane 65 |
| EPDC connector | 46 (DSI-2) | `qcom,mdss_dsi_epdc_cmd`，301x769 vid 模式 |
| 虚拟 connector | 29 (DSI-1) | 1024x758 cmd，出厂未启用 |
| EPDC encoder | 45 | |

**要点：connector 必须选 46（DSI-2），不是 29。** DSI-1 是虚设面板。

### 1.2 出厂（正常显示）时的拓扑

用 `tools/stockdump.c` 在 stock 上实测得到，这是**唯一可信的基准**：

```
CRTC 112  fb=136  modevalid=1  301x769 clk=21413 vref=90
CRTC  75  fb=126  modevalid=0
ENC  45   crtc=112
CONN 46   enc=45
PLANE 49  crtc=112  fb=126   (内核 waveform framebuffer)
PLANE 65  crtc=75   fb=136
```

`PLANE 49` 与 `CRTC 75` 上的 fb 都是内核自己 `msm_framebuffer_create_waveform()`
分配的波形缓冲，**用户态拿不到它们的 handle**（stock 上 `GETFB` 返回 -22，因为
归属 SurfaceFlinger 的 drm file）。

---

## 2. 构建链（已完全可用）

### 2.1 目录约定

本仓库是**设备树**，不是完整 Android 源码树。完整树在：

```
.build/fox_11/          # OrangeFox fox_11 (Android 11) repo 工作区
```

`build-orangefox.sh` 的行为：

1. `rsync` 本目录 → `$TREE/device/onyx/Poke5S/`
2. **先反向应用** `patches/*.patch`（把目标文件恢复干净），**再正向应用**
   —— 这样每次构建都以 patch 为准，不会出现"改了源码但 patch 落后"的漂移
3. 设置 `TARGET_PRODUCT=twrp_Poke5S`、`TARGET_BUILD_VARIANT=eng`
4. 生成 `/tmp/Poke5S/fox_env.sh`（OrangeFox 脚本需要）
5. 强制刷新 recovery ramdisk 里的 `libminuitwrp.so`
   （增量构建会漏拷，导致改了 DRM 代码但镜像里还是旧的）
6. 计算 `patches/` 指纹写进 `TW_DEVICE_VERSION`，镜像可自证版本
7. `mka recoveryimage`

### 2.2 常用命令

```bash
# 完整构建（默认 8 线程）
./build-orangefox.sh
./build-orangefox.sh -j16          # 指定并行度

# 用别处的源码树
ORANGEFOX_TREE=/path/to/fox_11 ./build-orangefox.sh

# 产物
.build/fox_11/out/target/product/Poke5S/OrangeFox-Unofficial-Poke5S.img
.build/fox_11/out/target/product/Poke5S/OrangeFox-Unofficial-Poke5S.zip
```

### 2.3 依赖

- 一台能跑 AOSP 11 的 Linux（Ubuntu 20.04 验证过）
- `repo` 同步的 OrangeFox `fox_11` 树
- 常规 AOSP 构建依赖（openjdk、bison、flex、libncurses 等）
- `python` 或 `python3`（脚本会自动做 shim）
- 约 250 GB 磁盘、16 GB 内存起步

### 2.4 patch 的组织方式

三个 patch 是**唯一权威源码**，不要直接改 `.build/fox_11/` 下的文件：

| 文件 | 作用域 | 内容 |
| --- | --- | --- |
| `patches/0001-minuitwrp-select-real-dsi-connector.patch` | `bootable/recovery/minuitwrp/graphics_drm.cpp` | 全部显示逻辑（见 §3） |
| `patches/0002-recovery-metadata-decrypt-diagnostics.patch` | `bootable/recovery/partition.cpp` | metadata 解密诊断日志 |
| `patches/0003-keymaster-4.1-graceful-without-servicemanager.patch` | `hardware/interfaces/keymaster/4.1/support/Keymaster.cpp` | 无 serviceManager 时优雅退出 |

改完显示逻辑后重新生成 patch 的流程：

```bash
# 1. 在干净的 .build/fox_11 上应用现有 patch
./build-orangefox.sh          # 或只手动应用 patch
# 2. 编辑 .build/fox_11/bootable/recovery/minuitwrp/graphics_drm.cpp
# 3. 用干净基线做 diff（干净基线 = 把 patch 反向应用后的样子）
diff -u <干净基线> .build/fox_11/bootable/recovery/minuitwrp/graphics_drm.cpp \
  > patches/0001-minuitwrp-select-real-dsi-connector.patch
# 4. 头部改成 a/ b/ 形式，然后验证可反向应用
cd .build/fox_11/bootable/recovery && \
  patch -p1 --dry-run -R -f -s < ../../../patches/0001-*.patch
```

> 干净基线可以这样重建：
> `cp -r bootable/recovery /tmp/clean && cd /tmp/clean && patch -p1 -R < .../0001-*.patch`

---

## 3. 显示链：已解决的部分

以下结论都是**在设备上实测**得到的，不是推测。按修复顺序：

### 3.1 已修复的真实缺陷

1. **CRTC 从未真正 modeset**（白屏主因之一）
   - 旧逻辑看到 `plane 49` 已绑 `crtc 112` 就"跳过 SetCrtc"，导致 `modevalid`
     从 1 变 0，DSI 时序完全没起来。
   - 修复：移除该跳过逻辑。现在稳定 `modevalid=1 301x769 clk=21413`。

2. **"EPDC arm cycle" 是自毁动作**
   - 旧代码先 `SetCrtc(...,fb=0,...)` 关掉 CRTC（返回 0 成功），再试图重新打开，
     而 `drm_enable_crtc` 用的是 `main_monitor_crtc->mode`，此刻已被清空 →
     重开恒返回 `-22`。
   - 日志特征：`EPDC arm cycle disable=0 enable=-22`。
   - 修复：整段删除，不做 CRTC 电源循环。

3. **ROI 必须两侧对称**（关键）
   - 内核 `_sde_crtc_check_rois()`（`0xc95b84`）：
     ```
     w8 = crtc_roi_present; w9 = connector_roi_present;
     if ((w8 ^ w9) != 0) -> "connector/crtc rois not updated together" -> -22
     ```
   - 旧代码只给 connector 设 ROI，导致 `SetCrtc` 连续 25 次 `-22`。
   - 修复：CRTC 与 connector 的 `sde_drm_roi_v1` **同时设 0**（0 = NULL = 全帧），
     修好后原子 modeset **一次成功**。

4. **EPDC 更新描述符格式错误**
   - `_sde_plane_set_epdc_upd()`（`0xcc1f30`，case 33/34）从用户指针
     `copy_from_user` **320 字节**，字段按 **32 位 int** 读取：
     ```
     +0  x        +4  y        +8  w        +12 h
     +16 waveform +20 update_mode +24 marker  +28 temp +32 flags
     ```
   - 旧代码用 `uint64_t` 并左移 16 位 → 内核读到垃圾宽度，日志出现
     `[x=-693734943 ...]`。
   - 修复：改为 `uint32_t parms[80]`，直接填原始像素值。

5. **波形模式取值**
   - 内核解析 `waveform.wbf` 后日志给出真实索引：
     `gc16[2] glr16[4] gld16[5] a2[6] gcc16[-1] glrc16[-1]`，
     `o_c_w_d_p(): waveform_mode_index = 4 / 5`。
   - 旧代码传 `255`（越界）。修复：用 **4 (glr16) 或 5 (gld16)**。

6. **`/dev/ebc` 的安全约束**（务必遵守）
   - `0x7000`、`0x7001`、`0x7003` **绝对不能调**：会让设备直接进 9008（实测两次）。
   - `0x700c` 必须传 **40 字节描述符**，传 4 字节 int 会让内核读到垃圾区域。
   - 已验证安全的命令：`0x700c`(提交更新) / `0x701d`(跑波形) / `0x7010`(等完成)
     / `0x7008` / `0x7009`。
   - `mmap(/dev/ebc)` 必须是 **3104768 字节**，其它 size 返回 EINVAL。
   - **重要结论（实测）**：即便在 stock 上、`buffer_fd` 有效、波形模式正确，
     只往 `/dev/ebc` 的 mmap 写像素也**不会**改变屏幕。**mmap 不是像素源**，
     它是同步/回读用的。像素真正的来源是 CRTC 上 plane 扫描的 DRM framebuffer。

### 3.2 `buffer_fd` 的来龙去脉（这是剩余卡点）

内核里有一个全局结构 `mdp_fb_primary`（`dword_219FD70` = `buffer_fd`）。
`onyx_epdc_ext_buf_sync_with_fb()`（`0xd36730`）在 `buffer_fd == -1` 时直接跳过同步：

```
onyx_epdc_ext_buf_sync_with_fb(): error! p_mdp_fb->buffer_fd is -1!!!
```

**写这个字段的函数只有一个**（反汇编逐条确认，无其它写入点）：

```
mdp_fb_info_update()  (0xd362e8)   <- 唯一写者
  <- msm_framebuffer_prepare_epdc()  (0xd2d000)   <- 唯一调用者
       <- __sde_plane_prepare_fb()  (0xcc4efc)    <- 入口一：prepare_fb 钩子
       <- __sde_plane_atomic_update() (0xcc0a70)  <- 入口二：commit 阶段 EPDC 分支
```

两条入口的条件（反汇编）：

- **入口一** `__sde_plane_prepare_fb`：需要该 plane 的 `FB_ID` 进入原子提交
  （设 `plane_state+1338` = fb_change）。
- **入口二** `__sde_plane_atomic_update`（`0xcc062c`）：
  ```asm
  ldrb w8, [x20, #80]   ; atomic_state->drm_update
  cbnz w8, 0xcc0648     ; 非 0 直接进 EPDC 分支 -> 调 msm_framebuffer_prepare_epdc
  ```
  即 `drm_update != 0` 就进，**不需要 FB_ID 变更**。

`drm_update` 由 `drm_epdc_update()`（`0x691318`）在 `drm_mode_atomic_ioctl` 里设置，
条件是提交里带 **connector 对象**（`obj_type == 0xC0C0C0C0`）。

### 3.3 卡在哪（当前唯一阻塞）

recovery 里 `buffer_fd` 恒为 -1（每次 boot 有 5 次报错），stock 里 0 次。
尝试过的路径与结果：

| 尝试 | 结果 |
| --- | --- |
| `SetPlane(49, 112, 内核波形fb129)` | 返回 0，但 `buffer_fd` 仍 -1（legacy 路径不走 prepare_fb）|
| `SetPlane(65, ...)` | `-22` / `-7` |
| 原子提交 plane 65（FB_ID+CRTC_ID）| `-7 (E2BIG)` |
| 原子提交 plane 68 / 72 | 同样 `-7` |
| 上述前先 prime `rotation` 属性 | prime 成功(0)，但 FB 提交仍 `-7` |
| 带 connector 的 banner commit（触发 `drm_update`）| 返回 0，但 EPDC 分支未生效 |
| 外部进程提交（非 master）| 全部 `-19 (ENODEV)`，plane 对象只对 master 可见 |

**`-7` 的出处已定位**：`sde_plane_rot_atomic_check`（`0xcc58c8`）在
`plane+1952 == 0`（旋转/CSC 资源块未初始化）时直接 `mov w22,#-7`。
`plane+1952` 由 `sde_plane_atomic_set_property`（`0xcc2c50`）从 SSPP 资源填充，
但**在 recovery 的 DRM 会话里这些资源块从未被初始化**，所以三个可提交 plane
（65/68/72）全部被拒。

而 `plane 49` 虽然在实际扫描，却**不出现在 `GETPLANE_RES`**，无法作为原子提交目标。

### 3.4 剩余工作：两条可选路线

> **v105 已根据外部参考工程（`docs/EXTERNAL-REFS.md`）修正了 4 处参数/逻辑**：
> `ebc_refresh` 与 `epdc_atomic_frame` 的 waveform/update_mode/flags 改为内核
> 验证过的真值（2 / 1 / 0x21000~0x31000），rect 改用 EPDC 面板尺寸 1024x758，
> 并在 atomic_frame 内部自行解析 ROI。**这些改动尚未在真机验证**（设备不在
> 手边），接上设备后先做 EXTERNAL-REFS §5.5 的只读确认再刷入。

**路线 A（推荐，风险低）—— 让 vendor display composer 建会话**

stock 上 `vendor.qti.hardware.display.composer` 打开 `/dev/dri/card0` 时会把
`plane+1952`、`buffer_fd` 这套私有状态建好。方案：

1. 在 recovery 里把 `vendor.qti.hardware.display.composer-service` 及其依赖
   打进 ramdisk 并起服务（`device.mk` 已有 `PRODUCT_SOONG_NAMESPACES` 铺垫）。
2. minui 的后端改为经由该服务提交帧（或让 composer 独占 DRM，minui 只写
   composer 暴露的 buffer）。
3. 好处：完全复用厂商路径，不需要继续逆内核私有状态机。

**路线 B（硬啃）—— 继续逆向 `plane+1952` 初始化**

1. 反编译 `sde_plane_init` 里 `plane+1952` 的赋值链，确认它依赖哪个 DT 属性
   或哪个 client cap / 属性提交顺序。
2. 若能在 recovery 里通过一次特定属性组合把它填上，则 plane 65 的 FB 提交
   就可通过，`prepare_fb` 随之登记 `buffer_fd`。
3. 起点函数：`sde_plane_atomic_set_property` = `0xcc1d68` / `0xcc1f30`，
   资源填充点 `0xcc2c50`，取资源 `0xcedb80`。

> 若要验证 `buffer_fd` 是否被写入，最快的办法是看 dmesg 是否出现
> `mdp_fb_info_update`（需 `dmesg` 有该函数日志），或看
> `onyx_epdc_ext_buf_sync_with_fb` 是否还在报 `-1`。

---

## 4. 解密链：现状与剩余工作

### 4.1 已经做了的

- `recovery/root/system/etc/recovery.fstab` 与 `twrp.flags` 里 `/data` 的 FBEv2
  参数完整（`fileencryption=...v2+emmc_optimized+wrappedkey_v0`、
  `metadata_encryption=...wrappedkey_v0`、`keydirectory=/metadata/vold/metadata_encryption`）。
- `device.mk` 打包了 `qcom_decrypt` / `qcom_decrypt_fbe`。
- `patches/0002` 在 `partition.cpp` 里加了 metadata 解密诊断日志，
  会打印 `ro.crypto.state` / `ro.crypto.type` / `Decrypt_Data entry` 等。
- `patches/0003` 修掉 keymaster 4.1 在缺 `serviceManager` 时的 `CHECK` 崩溃
  （这是之前 recovery 每 ~6 秒重启的元凶之一）。
- `recovery/root/vendor/lib64/` 带了 `libqtikeymaster4.so`、
  `vendor.qti.hardware.qseecom@1.0.so`、gatekeeper/boot 的 qti impl。

### 4.2 卡在哪

- `/metadata` 能挂上，但 `/data` 解不开。
- 根因是 **keymaster HAL 没真正跑起来**：`enumerateAvailableDevices()` 返回空集，
  于是拿不到 wrapped key 去解 `/data`。
- qseecomd 的启动时机是在 `on property:sys.boot_completed=1`，而 recovery 的
  解密发生在更早的 `Decrypt_Data` 阶段 —— **时序对不上**。

### 4.3 剩余工作

1. 把 `qseecomd`（及 gatekeeper/keymaster 相关 service）提前到
   `on fs` 之后、`Decrypt_Data` 之前启动，确保解密时 HAL 已就绪。
2. 确认 `Keymaster.cpp` 里 `enumerateAvailableDevices()` 返回空集后，
   `keymaster4.1` 的实现是否能回退到 qti 的 keymaster device
   （`vendor.qti.hardware.keymaster@4.0` / `libqtikeymaster4.so`）。
3. 用 `tools/` 里的思路抓 `dmesg | grep -i qseecom` 验证 TEE 通信是否成功。
4. 可参考 stock 的 `/vendor/etc/vintf/manifest.xml` 里 keymaster/qseecom 的声明，
   补齐 recovery 侧 service 定义。

---

## 5. 本地调试工具（`tools/`）

全部是**设备端静态编译的 ARM64 小程序**（`-nostdlib`，直接 syscall），
放到 `/data/local/tmp/` 执行即可。编译示例：

```bash
CLANG=.build/fox_11/prebuilts/clang/host/linux-x86/clang-r353983c/bin/ld.lld
clang --target=aarch64-linux-android28 -nostdlib -static -ffreestanding \
      -fno-builtin -O1 -Wl,-e,_start -fuse-ld=$CLANG \
      -o .build/foo tools/foo.c
adb push .build/foo /data/local/tmp/foo && adb shell chmod 755 /data/local/tmp/foo
```

| 工具 | 用途 |
| --- | --- |
| `stockdump.c` | **最有用**：打印 CRTC/ENC/CONN/PLANE 全部拓扑与绑定 |
| `drmprops.c` / `drmprops2.c` | dump 某个 DRM 对象的全部属性 id/value |
| `plane_check.c` / `bindchk.c` | 查 plane 的 crtc/fb 绑定 |
| `p68.c` 派生 | 列出可枚举 plane 的属性及**数组下标**（EPDC 属性在 13/14）|
| `pc.c` 派生 | 查 plane 的 `possible_crtcs` |
| `fbget.c` | 对指定 fb id 做 GETFB + MAP_DUMB + mmap |
| `wfmode.c` | 用指定波形模式跑 `0x700c/0x701d/0x7010` |
| `ebc_*.c` | 一系列 `/dev/ebc` 试验（注意 §3.1 第 6 条的安全约束）|
| `sahara_up.c` | **EDL 救援**，见 §6 |
| `epdc-*.py` | 从 `k_boot.img` 里恢复 EPDC 相关符号/ioctl 表的辅助脚本 |

> 注意：`graphics_drm.cpp` 的调试版本在 `.build/fox_11/...` 下，**不进 git**，
> 只以 patch 形式入库。用 `tools/stockdump.c` 等验证时，请把编译产物 push 到
> `/data/local/tmp/`，不要留在源码树里。

---

## 6. 变砖救援（务必先读）

设备一旦进 **9008（EDL）**（USB 显示 `05c6:9000` 或 `05c6:900e`），可以救回来：

```bash
# 1. 找到当前 USB 节点
for d in /sys/bus/usb/devices/*/; do
  [ -f "$d/idVendor" ] || continue
  echo "$(cat $d/idVendor):$(cat $d/idProduct) $(basename $d) \
        bus=$(cat $d/busnum) dev=$(cat $d/devnum)"
done
# 找 05c6:9008 / 05c6:900e，对应 /dev/bus/usb/<bus>/<dev>

# 2. 编译并运行 Sahara 上传器（需要 root）
cd <repo>
gcc -O2 -o .build/sahara_up tools/sahara_up.c
sudo -n .build/sahara_up /dev/bus/usb/003/084 qcs2290.elf

# 3. 上传成功后设备会自动重启
```

坑：
- **接收包必须一次请求满 512 字节**，请求 8 字节会触发 xHCI EOVERFLOW / babble。
- 普通用户打不开 USB 节点，必须 `sudo -n`。
- USB reset 后节点号可能变，重新枚举。
- `qcs2290.elf` 是 firehose loader（603348 字节），已入库。

> **不要**再调 `/dev/ebc` 的 `0x7000` / `0x7001` / `0x7003`，这是把设备打进 9008
> 的直接原因。

---

## 7. 刷机与验证的标准流程

```bash
# 刷 recovery_a（stock 或 recovery 下都可以，recovery 下免 su）
adb push .build/fox_11/out/target/product/Poke5S/OrangeFox-Unofficial-Poke5S.img \
         /data/local/tmp/new.img
adb shell 'dd if=/data/local/tmp/new.img of=/dev/block/by-name/recovery_a bs=1M'
adb shell sync

# 回读校验（务必做，之前踩过 dd 静默失败的坑）
adb shell 'dd if=/dev/block/by-name/recovery_a of=/data/local/tmp/rb.img bs=1M'
adb pull /data/local/tmp/rb.img /tmp/rb.img
md5sum /tmp/rb.img .build/fox_11/out/target/product/Poke5S/OrangeFox-Unofficial-Poke5S.img

# 重启进 recovery
adb reboot recovery

# 抓版本标记与显示日志
adb shell 'grep -E "POKEFIX-drm-select|EPDC|buffer_fd|EBC" /tmp/recovery.log'

# 背光（恢复模式下 TWRP 默认可能不亮）
adb shell 'echo 255 > /sys/class/backlight/panel1-backlight/brightness'
```

**验证纪律**：不要以 `ret == 0` 判定成功。必须同时满足
1. `/tmp/recovery.log` 里有正确的版本标记；
2. `dmesg` 里没有 `buffer_fd is -1`；
3. **屏幕上真的能看到 UI**（这块屏是墨水屏，需要用户肉眼确认）。

---

## 8. 参考：关键内核函数地址（静态基址 0x0 的 Image）

> 全部来自 `k_boot.img` 的 IDA/objdump 分析。运行时地址 = 静态 + KASLR 偏移
> （可在设备上 `cat /proc/kallsyms | grep <name>` 拿到真实地址，
> 需先 `echo 0 > /proc/sys/kernel/kptr_restrict`）。

| 函数 | 地址 |
| --- | --- |
| `epdc_ioctl` | `0x53f550` |
| `mdp_fb_info_init` | `0xd35f10` |
| `mdp_fb_info_update` | `0xd362e8` |
| `msm_framebuffer_prepare_epdc` | `0xd2d000`（内部块 `0xd2d258`）|
| `msm_framebuffer_create_waveform` | `0xd2df50` |
| `onyx_epdc_ext_buf_sync_with_fb` | `0xd36730` |
| `__sde_plane_prepare_fb` | `0xcc4e24` |
| `__sde_plane_atomic_update` | `0xcc05d8` |
| `sde_plane_atomic_set_property` | `0xcc1d68` / 主体 `0xcc1f30` |
| `_sde_plane_set_epdc_upd` | `0xcc1f30` (case 33) |
| `sde_crtc_atomic_check` | `0xc94660` |
| `_sde_crtc_check_rois` | inlined @ `0xc95b84` |
| `sde_plane_rot_atomic_check` | `-7` 点 @ `0xcc58c8` |
| `drm_epdc_update` | `0x691318` |
| `drm_mode_atomic_ioctl` | `0x698750` |
| `sde_plane_init`（`plane+1952` 赋值）| 填充点 `0xcc2c50` |

---

## 9. 明确不要做的事

1. 不要为"绕过"而 patch 内核 —— 本工程只改 userspace（TWRP + 少量框架），
   保持内核原厂可回滚。
2. 不要把 `.build/`、`out/`、`*.img`、`*.zip`、`original/` 提交进 git（已在
   `.gitignore` 排除）。
3. 不要在没有 EDL 救援手段的机器上做 `/dev/ebc` 实验。
4. 不要用 `ret == 0` 当作"显示已修好"的证据。
5. 不要在未确认目标设备的情况下执行 `dd`（务必先 `ls -l /dev/block/by-name/`）。

---

## 10. 最短上手路径（给接手者）

```bash
# 1. 拿仓库
git clone git@github.com:nekohashizuku2333333333/twrp_device_onyx_poke5s.git
cd twrp_device_onyx_poke5s

# 2. 准备 OrangeFox 源码树（若已有可跳过）
mkdir -p .build && cd .build
repo init -u https://gitlab.com/OrangeFox/Manifest.git -b fox_11.0
repo sync -j8
cd ..

# 3. 构建
./build-orangefox.sh

# 4. 刷入 + 验证（见 §7）
```

然后按 §3.4 选一条显示路线推进，按 §4.3 推进解密。
每改一轮：重新生成 patch → 构建 → 刷入 → 回读校验 → 抓日志 → 肉眼确认屏幕。
