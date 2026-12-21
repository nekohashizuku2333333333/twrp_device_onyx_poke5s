# 构建环境从零搭建

> 目标：在一台干净机器上，从 clone 仓库到产出一个可刷入的 recovery.img。
> 验证环境：Ubuntu 20.04 / 22.04 x86_64。

---

## 1. 硬件要求

| 项 | 最低 | 建议 |
| --- | --- | --- |
| 磁盘 | 200 GB | 300 GB SSD |
| 内存 | 16 GB | 32 GB（`-j8` 时）|
| CPU | 4 核 | 8 核以上 |

AOSP 11 全量同步 + 构建的目录大约 150–200 GB。

---

## 2. 系统依赖

```bash
sudo apt update
sudo apt install -y \
  git curl python3 python-is-python3 \
  bc bison build-essential ccache flex g++-multilib gcc-multilib \
  gnupg gperf imagemagick lib32ncurses5-dev lib32readline-dev \
  lib32z1-dev libelf-dev liblz4-tool libncurses5 libncurses5-dev \
  libsdl1.2-dev libssl-dev libxml2 libxml2-utils lzop pngcrush \
  rsync schedtool squashfs-tools xsltproc zip zlib1g-dev openjdk-8-jdk \
  unzip fontconfig
```

> AOSP 11 需要 OpenJDK 8。若系统默认是 11/17，请显式切到 8：
> ```bash
> sudo update-alternatives --set java /usr/lib/jvm/java-8-openjdk-amd64/jre/bin/java
> ```

`repo`：

```bash
mkdir -p ~/bin && curl -s https://storage.googleapis.com/git-repo-downloads/repo > ~/bin/repo
chmod a+x ~/bin/repo && export PATH=~/bin:$PATH
```

---

## 3. 同步 OrangeFox fox_11

```bash
git clone git@github.com:nekohashizuku2333333333/twrp_device_onyx_poke5s.git
cd twrp_device_onyx_poke5s
mkdir -p .build && cd .build

git config --global user.name  "Your Name"
git config --global user.email "you@example.com"

repo init -u https://gitlab.com/OrangeFox/Manifest.git -b fox_11.0
repo sync -j8 --force-sync --no-clone-bundle --no-tags
```

同步完成后应有 `.build/fox_11/build/make`。

> 若网络不稳，可反复 `repo sync -j4`，repo 会增量补齐。

---

## 4. 构建

```bash
cd ..                 # 回到设备树根目录
./build-orangefox.sh  # 默认 -j8
```

首次构建约 40–90 分钟（取决于机器）。之后增量约 2 分钟。

产物：

```
.build/fox_11/out/target/product/Poke5S/OrangeFox-Unofficial-Poke5S.img
.build/fox_11/out/target/product/Poke5S/OrangeFox-Unofficial-Poke5S.zip
```

---

## 5. 常见构建错误

| 症状 | 原因 / 处理 |
| --- | --- |
| `Could not find ui.xml for TW_THEME: not set` | `TARGET_PRODUCT` 丢了。原因是用 `$(lunch ...)` 包了一层。`build-orangefox.sh` 已经规避，别自己重写 lunch |
| `Product selection failed: got 'aosp_arm'` | 同上 |
| `No Android tree at: ...` | 没设 `ORANGEFOX_TREE`，或 `.build/fox_11` 未同步 |
| 改了 `graphics_drm.cpp` 但镜像没变 | 增量构建漏拷 ramdisk 里的 `libminuitwrp.so`。脚本会自动检测并刷新；若手动构建需删 `recovery/root/relink_*_timestamp` |
| `python: command not found` | 装 `python-is-python3`，或依赖脚本内的 shim |
| `ninja: error: unknown target` | `source build/envsetup.sh` 失败，检查是否 `set -u` 干扰 |
| patch 应用失败 | `patches/*.patch` 与源码树版本不匹配，先确认 `bootable/recovery` 的 commit（OrangeFox fox_11.0）|

---

## 6. 内核 / prebuilt

本工程**不编译内核**，使用 stock 内核镜像：

```
prebuilt/kernel     # boot 内核（4.19.157-perf-g833f7eb11325-dirty）
prebuilt/dtb.img    # device tree blob
prebuilt/dtbo.img   # recovery DTBO（必须，否则 DRM 打不开）
```

`BoardConfig.mk` 里 `TARGET_FORCE_PREBUILT_KERNEL := true`。

> 注意：stock 的 **recovery** 内核和 **boot** 内核不是同一个镜像。
> `prebuilt/kernel` 对应 boot 内核；如需逐字节匹配 stock recovery，
> 需从 `original/` 的分区转储里提取 recovery_a 的内核。

---

## 7. 目录结构速查

```
.
├── Android.bp / Android.mk / AndroidProducts.mk
├── BoardConfig.mk              # 关键：分区、内核、DTB、DTBO
├── device.mk                   # 打包清单（含 qcom_decrypt、display 依赖）
├── twrp_Poke5S.mk              # 产品定义（原 omni_Poke5S.mk）
├── vendorsetup.sh
├── extract-files.sh            # 从 stock 拉 blob
├── build-orangefox.sh          # 构建入口（应用 patch + mka）
├── patches/                    # ★ 唯一权威源码改动
│   ├── 0001-minuitwrp-select-real-dsi-connector.patch
│   ├── 0002-recovery-metadata-decrypt-diagnostics.patch
│   └── 0003-keymaster-4.1-graceful-without-servicemanager.patch
├── prebuilt/                   # kernel / dtb / dtbo
├── recovery/root/              # ramdisk 覆盖层
│   ├── init.recovery.*.rc
│   ├── system/bin/poke5s-probe.sh
│   ├── system/etc/{recovery.fstab,twrp.flags}
│   └── vendor/{lib64,waveform,manifest.xml}
├── tools/                      # 设备端调试小程序（C/Python 源码）
├── qcs2290.elf                 # EDL firehose loader
└── docs/                       # ★ 本目录
```

---

## 8. 验证构建产物版本

镜像里嵌了 `TW_DEVICE_VERSION := NSZ-<patch指纹>`，
刷入后 recovery 启动横幅和 `getprop ro.twrp.version` 都能看到。
也可以直接查 `strings`：

```bash
strings .build/fox_11/out/target/product/Poke5S/OrangeFox-Unofficial-Poke5S.img \
  | grep POKEFIX-drm-select
# 例：POKEFIX-drm-select-v104
```
