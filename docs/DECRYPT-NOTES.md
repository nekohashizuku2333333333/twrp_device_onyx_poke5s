# 解密链（FBEv2）技术参考

> 配套 `docs/HANDOFF.md` 使用。

---

## 1. 加密参数（从 stock 的 fstab/props 读出）

```
/data:
  fileencryption=aes-256-xts:aes-256-cts:v2+emmc_optimized+wrappedkey_v0
  metadata_encryption=aes-256-xts:wrappedkey_v0
  keydirectory=/metadata/vold/metadata_encryption
  checkpoint=fs

/metadata:
  ext4, first_stage_mount
```

- `/data` = `mmcblk0p77`（by-name: `userdata`）
- `/metadata` = `mmcblk0p41`（by-name: `metadata`）
- 是 **FBEv2 + wrapped key**：真正的密钥材料由 TEE（qseecom/keymaster）包裹，
  所以必须先让 keymaster HAL 可用。

## 2. 解密链路（TWRP 侧）

```
Decrypt_Data
  -> 读 ro.crypto.state / ro.crypto.type
  -> 找 Key_Directory（=/metadata/vold/metadata_encryption）
  -> 挂 /metadata
  -> 从 metadata 读 wrapped key 描述
  -> 调 keymaster HAL 解 wrapped key
  -> 得到 raw key -> fscrypt 解 /data
```

## 3. 当前断点

`/metadata` 能挂上（`recovery.fstab` 里它是 `first_stage_mount`），
但走到 keymaster 这一步失败：`enumerateAvailableDevices()` 返回空集，
拿不到 keymaster device，wrapped key 解不开，`/data` 解不了。

`patches/0002` 加的诊断日志会打印：
```
I:POKEFIX: set ro.crypto.state=encrypted from Key_Directory='...'
I:POKEFIX: set ro.crypto.type=file from Key_Directory
I:POKEFIX: /data mount failed; Is_Present=1 Key_Directory='...'
I:POKEFIX: crypto.state='...' crypto.type='...' crypto.ready='...'
I:POKEFIX: Decrypt_Data entry: found=1 encrypted=1 decrypted=0 keydir='...'
I:POKEFIX: calling fscrypt_mount_metadata_encrypted(dev='/dev/block/mmcblk0p77', mnt='/data')
```
日志显示流程能进到 `fscrypt_mount_metadata_encrypted`，但 key 拿不到。

## 4. 关键疑点：qseecomd 启动时机

`recovery/root/init.recovery.qcom.rc`：

```
on property:sys.boot_completed=1
    start qseecomd
```

而 recovery 的 `Decrypt_Data` 在**启动早期**就执行了，早于 `sys.boot_completed`。
也就是说解密时 qseecomd 还没起来，TEE 通道不可用。

## 5. 建议的修法（按优先级）

### 5.1 提前 qseecomd

把服务启动点前移，例如在 `on fs` 之后（`/metadata` 挂载前）就起，
并加 `wait` 确保 device node 存在。需要确认 `qseecomd` 的 sepolicy 在
recovery 上下文下允许运行。

### 5.2 确认 keymaster device 真的被探测到

- stock 侧声明在 `/vendor/etc/vintf/manifest.xml`（可 `adb pull` 下来对照）
- recovery 侧要保证 `recovery/root/vendor/lib64/hw/` 里的：
  - `android.hardware.gatekeeper@1.0-impl-qti.so`
  - `android.hardware.boot@1.0-impl-1.1-qti.so`
  以及 `libqtikeymaster4.so`、`libQSEEComAPI.so` 等能被 linker 找到
- `patches/0003` 把 `Keymaster.cpp` 的 `CHECK(serviceManager)` 改成优雅返回空集，
  这是"避免崩溃"，但**不等于**keymaster 可用。需要进一步让
  `enumerateAvailableDevices()` 返回 qti 的实现。

### 5.3 备选：直接用 `libqtikeymaster4.so` 的接口

如果 HIDL 路走不通，可以考虑在 TWRP 里直接调用 qti keymaster 的 C 接口
（`libkeymasterdeviceutils.so` / `libqtikeymaster4.so` 导出），绕过 HIDL 服务发现。

## 6. 排查命令

```bash
# metadata 是否挂上
mount | grep metadata
ls -la /metadata/vold/metadata_encryption

# qseecom 是否起来
ps -A | grep -iE "qseecom|keymaster|gatekeeper|keystore"
ls -l /dev/qseecom /dev/ion 2>/dev/null

# TEE 通信
dmesg | grep -iE "qseecom|qsee|tz|keymaster"

# 密钥目录内容（只读，不要改）
ls -laR /metadata/vold/ 2>/dev/null | head -40

# crypto 状态
getprop | grep -iE "crypto|vold"
```

## 7. 备份与回滚

- `/data` 是用户数据，**任何写操作前先确认设备是测试机**。
- 分区表与关键分区备份思路见 README 里 "original/backup_dir.7z" 相关段落
  （`original/` 不进 git，需自行保存）。
- 有 EDL 兜底（见 HANDOFF §6）才做解密实验。
