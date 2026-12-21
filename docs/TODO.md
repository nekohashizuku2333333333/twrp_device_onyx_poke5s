# 剩余工作清单

> 可直接当作任务列表使用。按优先级排列，每项都写清了「为什么」「怎么做」
> 「怎么验证」。细节见 `docs/HANDOFF.md` 对应章节。

---

## A. 显示：让 recovery 出图（最高优先级）

当前阻塞：`mdp_fb.buffer_fd` 恒为 -1，`0x701d` 刷新被静默丢弃。

### A-1 路线一：引入 vendor display composer（推荐先试）

- [ ] 确认 stock 的 composer 服务与依赖
  ```bash
  adb shell 'ls -l /vendor/bin/hw/ | grep -i compositor'
  adb pull /vendor/bin/hw/android.hardware.graphics.composer@2.4-service
  adb pull /vendor/etc/vintf/manifest.xml
  ```
- [ ] 把 composer 二进制 + 依赖库加进 `recovery/root/vendor/`
- [ ] 在 `init.recovery.qcom.rc` 里加 service（`on fs` 之后启动）
- [ ] `device.mk` 补 `RECOVERY_LIBRARY_SOURCE_FILES`
- [ ] minui 后端改为通过 composer 提交帧（或 composer 独占 DRM，minui 写它暴露的 buffer）
- [ ] **验证**：`dmesg | grep -c "buffer_fd is -1"` 应为 0；屏幕可见 UI

### A-2 路线二：逆向 plane+1952 初始化

- [ ] 反编译 `sde_plane_init`，找 `plane+1952`（`0xcc2c50` 处的写入）依赖条件
- [ ] 确认是哪个 DT 属性 / client cap / 属性提交顺序触发 `0xcedb80` 取资源
- [ ] 在 recovery 里复现该初始化
- [ ] **验证**：`ATOMIC(plane 65, fb X)` 返回 0 而非 -7

### A-3 保底诊断（无论走哪条路都先做）

- [ ] 确认 `__sde_plane_atomic_update` 的 EPDC 分支是否被调用
      （`drm_update != 0` 时应进 `0xcc0648`）
- [ ] 若进了但 `buffer_fd` 仍 -1，检查 `msm_framebuffer_prepare_epdc` 内
      `sub_D31648`（dma-buf sg_table）是否返回 -1
- [ ] 记录每一轮：版本标记 + dmesg 摘要 + 屏幕照片

---

## B. 解密：解开 /data（次高优先级）

当前阻塞：keymaster 拿不到 device，qseecomd 启动晚于 `Decrypt_Data`。

- [ ] 把 `qseecomd` 启动点从 `on property:sys.boot_completed=1` 前移到 `on fs` 之后
- [ ] 确认 `qseecomd` 在 recovery 的 sepolicy 下可运行
      ```bash
      dmesg | grep -iE "avc.*qseecom|qseecom.*denied"
      ```
- [ ] 让 keymaster HAL 真正枚举到设备
      - 检查 `recovery/root/vendor/lib64/hw/` 里的 impl 是否被加载
      - 检查 `manifest.xml` 里 keymaster/qseecom 声明
- [ ] 若 HIDL 路不通，评估直连 `libqtikeymaster4.so` / `libkeymasterdeviceutils.so`
- [ ] **验证**：
  ```bash
  # /data 能挂上
  mount | grep ' /data '
  # 能列出目录
  ls /data | head
  ```

---

## C. 构建与工程卫生（随手做）

- [ ] 确认 `./build-orangefox.sh` 在干净 clone 上一次通过
- [ ] 确认 `patches/*.patch` 都能反向应用（HANDOFF §2.4）
- [ ] 确认 `.gitignore` 没有漏掉新的构建产物
- [ ] 若改了显示代码，重新生成 `patches/0001-*.patch`

---

## D. 文档维护

- [ ] 每解决一个卡点，在 `docs/HANDOFF.md` §0 状态表里更新
- [ ] 新的内核函数地址补到 HANDOFF §8 表格
- [ ] 新的安全约束（尤其是 `/dev/ebc` 相关）补到 DISPLAY-NOTES §3

---

## E. 明确不要做

- 不为绕过而 patch 内核（保持可回滚）
- 不在没有 EDL 兜底时做 `/dev/ebc` 实验
- 不用 `ret == 0` 当"显示已修好"的证据
- 不提交 `.build/`、`*.img`、`*.zip`、`original/`

---

## 验证记录模板

每轮改动建议记一条，便于回溯：

```
版本：POKEFIX-drm-select-vXXX
改动：
构建：./build-orangefox.sh  -> OK / 失败(原因)
刷入：recovery_a  md5=<...>  回读一致=是/否
日志：grep -E "POKEFIX|buffer_fd" /tmp/recovery.log ->
     <关键行>
内核：dmesg | grep -c "buffer_fd is -1" = <n>
屏幕：<用户确认：白屏/黑屏/可见 UI/局部残影>
结论：
```
