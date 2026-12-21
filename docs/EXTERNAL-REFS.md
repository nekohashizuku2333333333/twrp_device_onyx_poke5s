# 外部参考工程研究（palma2pro / c69 / inkpalm5）

> 本轮系统研究了三个开源工程，目的是搞清 Onyx 类墨水屏设备的刷新机制，
> 并据此确定 Poke5S 上正确的实现路线。
>
> 结论先行：**Poke5S 之前的判断是对的（刷新走 DRM plane 属性 + 原子提交），
> 但缺了一个关键实现细节 —— 属性必须加在「已经在本次 request 里的对象」上，
> 而不是新建一个 plane 提交。** 详见 §4。

---

## 1. 三个工程的定位

| 工程 | 平台 | 与我们相似度 | 价值 |
| --- | --- | --- | --- |
| `spavikevik/palma2pro-eos` | SM7225 (bengal 兄弟) + Android 15 | **高**（同 Onyx EPDC 驱动谱系）| 把 `/dev/ebc` ioctl、40 字节更新结构、DRM plane 属性刷新路径讲得最透 |
| `7sarus/android_device_onyx_c69` | Bengal + Android 11 | **最高**（同 SoC 代、同 Android 版本）| 印证"同样的卡点"，但其 graphics_drm.cpp 是原版，未解决 |
| `at10ti0n/inkpalm5-android11` | 全志 + Android 11 | 中（架构可借鉴）| `libepdfix.so` LD_PRELOAD + 自持 surface 的模式最省力 |

---

## 2. palma2pro-eos：关键事实

来源：`THIRD_PARTY.md`、`docs/03-ebc-api.md`、`docs/11-epd-update-path.md`、`src/epdcshim.c`。

### 2.1 `/dev/ebc` ioctl 编号谱系

Onyx 的 EPD 驱动是 **Rockchip EBC 设计的移植**。基数 `0x7000` 和 `ebc_buf_info`
结构形状来自上游。两处修正：

- Onyx 在 `0x7002` 插入了 `GET_EBC_DRIVER_SN`，导致 `0x7001` 以上的编号**整体 +1**
- 但 **`SET_EBC_SEND_UPDATE = 0x700c` 没有偏移**，它是从 Onyx 自己的
  SurfaceFlinger 调用点反推出来的，不是从上游推的

> 这解释了我们早期为什么按上游编号推导会在 `0x7001` 附近踩坑（我们的
> `0x7001` 曾经把设备打进 9008）。

### 2.2 `0x7000` 会**阻塞**

`EBC_GET_BUFFER`（`0x7000`）会阻塞。上游文档有记载，palma2pro 也"用惨痛代价
确认"了。**我们在 Poke5S 上也踩过：`0x7000` 直接把设备打进 EDL。**

### 2.3 三条路径的分工（核心结论）

palma2pro 用三种手段（dmesg 无条件日志、ptrace、LD_PRELOAD）测了七类操作，
结论是：

| 路径 | 实际角色 |
| --- | --- |
| `/dev/ebc` `0x700c` `SET_EBC_SEND_UPDATE` | **只在全屏事件（如亮屏）出现**，不是逐帧路径 |
| `/dev/ebc` `0x7210` / `0x7211` | 发给 Lattice FPGA 的 **TCON debounce 参数**，也不是刷新 |
| **DRM plane 属性 + 原子提交** | **真正的逐帧刷新路径** |

实测证据：滚动、启动应用、快速滑动**都不产生** `0x700c`；整个会话只有亮屏时
出现一次 `SET_EBC_SEND_UPDATE -- magic[3] ... flags = 0x11000`。

### 2.4 DRM plane 属性刷新路径（与我们完全一致）

palma2pro 用 `drmprops.c` 枚举出：372 个属性里，只有两个是 Onyx 加的，
都在 **plane** 上：

```
EPDC_UPDATE_PARMS_ADDR   (用户态指针，kernel copy_from_user 320 字节)
EPDC_UPDATE_CNT          (有效条目数，0..8)
```

每帧序列：

1. 把 `EPDC_UPDATE_PARMS_ADDR` 指向一个 40 字节结构数组
2. 设 `EPDC_UPDATE_CNT` = 条目数
3. 发 **DRM 原子提交**
4. 内核读数组，驱动 EPD

**数组元素就是那个 40 字节结构**：
```
+0x00 rect[4]        x, y, w, h（或 l, t, r, b）
+0x10 waveform_mode
+0x14 update_mode
+0x18 update_marker
+0x1c temp
+0x20 flag
+0x24 reserved
```

这与我们反汇编 `_sde_plane_set_epdc_upd`（`0xcc1f30`，case 33，copy 320 字节，
字段 32 位）得到的**完全一致**。

### 2.5 真正的关卡（不是计数，是尺寸）

palma2pro 的 `docs/11` 纠正了一个重要误判：

> `__sde_plane_atomic_update_epdc` **会拒绝任何尺寸不等于面板尺寸的 plane**。

```asm
e4e770:  ldp   w21, w20, [x22, #0x28]  ; fb width, height
e4e788:  ldr   w8,  [x27, #0x1360]     ; panel width
e4e78c:  cmp   w21, w8
e4e790:  b.ne  <error>
e4e794:  ldr   w8,  [x27, #0x1364]     ; panel height
e4e798:  cmp   w20, w8
e4e79c:  b.ne  <error>
```

- `stride` 和 `fb_width` 只打日志、**不比较**，所以 gralloc 的 1664 vs 1648
  对齐填充无关紧要
- 所有被拒的提交都是**局部 plane**（动画帧 height 785..823、导航栏 width 53）
- 在 client composition 下整屏塌缩成一个全屏 plane，检查才通过

**这条对 Poke5S 很关键**：任何提交的 plane 必须和面板尺寸严格一致
（我们这里是 301x769 / 1024x758 的关系要再核对，见 DISPLAY-NOTES §6）。

### 2.6 `cnt == 0` 时面板"忠实地显示空缓冲"

palma2pro 用 `src/ebcfb.c` 直接读 `/dev/ebc` 缓冲验证：即使 SF 合成正确、
全屏 plane 通过尺寸检查，`/dev/ebc` 仍是 100% `0xff`。结论：

> 面板不是"显示失败"，而是**忠实地显示了一块空缓冲**。
> 因为 `upd_data_cnt == 0`，内核的 submit 迭代 0 个矩形，什么也没拷贝。

这正好对上 Poke5S 的 `frame EPDC update plane 49 ... -> 0`：**返回 0 不代表
真的刷新了，cnt 对应的数组内容/平面不对，内核就什么也不做。**

### 2.7 epdcshim 的实现要点（最有价值的工程细节）

`src/epdcshim.c` 是 LD_PRELOAD 到 composer 的 `libdrm` 调用上，**只做属性注入**：

1. hook `drmModeAtomicAddProperty` —— **只记录**哪些对象 id 进入了本次 request
2. hook `drmModeAtomicCommit` —— 在真正 commit 前，**只给「composer 自己放进
   request 的那个 plane」加** `EPDC_UPDATE_PARMS_ADDR` 和 `EPDC_UPDATE_CNT`
3. 关键注释（直接引用）：

   > Adding a property for an object that is not otherwise in the atomic request
   > pulls that object into the request, which can make an otherwise valid commit
   > fail. So we never guess: drmModeAtomicAddProperty is hooked purely to record
   > which object ids the composer itself put in the current request, and at
   > commit time we only touch those.

**这正是我们 Poke5S 上 `-7` 的根源**：我们一直在**主动把 plane 65/68/72 拉进
request**，而内核因为这个 plane 不在 composer 的合法组合里、旋转资源未初始化，
直接返回 `-E2BIG`。palma2pro 的做法是**不拉新对象，只在已存在的对象上补属性**。

### 2.8 其他工程细节

- `update_marker` **必须每次唯一递增**。palma2pro 注释：重复 marker 会和上一次
  冲突，"left the panel mid-waveform and BLANK"，dmesg 里 `Waiting for update
  marker magic[1] complete` 会刷屏。**我们之前传固定 marker 也遇到过类似现象。**
- `flag` 典型值：`0x21000`（普通合成）、`0x31000`（全刷）、`0x11000`（亮屏）。
  我们之前传 `0`，可能不被接受。
- `waveform_mode`：2 = GC16 全刷（最明显），12 = 普通合成（SDM 日志里见过）。
- 支持 **最多 8 个矩形**（8 × 40 = 320 字节），超出要合并。
- damage 共享内存（`/dev/epdc/damage`，seqlock）是他们为了做**局部刷新**加的，
  首版不需要，全屏一个矩形即可（只是会闪）。

---

## 3. c69：最相似，但同样没解决

`7sarus/android_device_onyx_c69`：

- SoC：Qualcomm Scuba / Bengal（**和 Poke5S 同代**）
- Android 11（**和 Poke5S 同版本**）
- 面板：6.0" E-Ink Carta **758 × 1024**
- E-Ink PMIC：TI **TPS6518x**（I2C @ 0x68）
- 软件 EPDC：`soc:sepdc_mfd`

它的 README 「Current Status」写得非常诚实：

| 功能 | 状态 |
| --- | --- |
| 构建 / CI | 正常 |
| 内核启动 | 正常 |
| USB / ADB | 正常 |
| **E-Ink 显示** | **坏：只有两条黑条，DRM/EPDC 画不出 TWRP GUI** |
| 触摸 / UI | 被显示问题阻塞 |

它的 `patches/graphics_drm.cpp` 是**原版 minui DRM 后端**（562 行，没有 EPDC
特殊处理），所以它也没解决 —— **印证了"只改 minui 的 DRM 后端不够"这一点**。

它的价值在于：确认 Poke5S 的卡点不是个例，而是这一代 Onyx 设备的共性；
即使硬件链路（`sepdc_mfd` + TPS6518x）不同，卡点同为"EPDC 不出图"。

---

## 4. inkpalm5：架构模板（最省力）

`at10ti0n/inkpalm5-android11` 是全志平台，与高通 SDE 完全不同，但它的**分层
架构**是目前跑通墨水屏 TWRP 最省力的模板。

### 4.1 分层

```
TWRP GUI
  -> GRSurface（自持，720x1280 RGBA8888，普通 calloc 内存）
  -> epd_surface（转 Y8 + 旋转）
  -> epd_glue（校验 / 抑制未变帧 / 成功才 commit）
  -> epd_present_y8（ION + ion_sync_fd + ioctl 0x406）
```

关键设计：**自己拥有 surface，不去探测 framebuffer**。

> "WE OWN THE SURFACE. It is not discovered from a framebuffer: it is defined
> here as 720x1280 RGBA8888 ... That removes the fb0 24-bpp / GGL-format
> mismatch from the correctness path entirely."

### 4.2 epd_glue 的三条铁律

```c
int epd_glue_flip(const epd_surface *src) {
    if (!epd_surface_to_y8(src, g_rot, g_frame)) return EPD_GLUE_ERR_SURFACE;
    if (!epd_frame_changed(g_frame)) { n_suppress++; return EPD_FLIP_SUPPRESSED; }
    if (g_present(g_frame) != 0) return EPD_GLUE_ERR_PRESENT;  /* NO commit, NO retry */
    epd_frame_commit(g_frame);      /* 只有成功才 commit，失败下一帧可重试 */
    n_present++;
    return EPD_FLIP_PRESENTED;
}
```

1. **surface 不匹配就硬报错**，不静默适配（"a silent adaptation here would
   produce a plausible but wrong image on a device we cannot see"）
2. **未变化帧直接抑制**，不重复刷（省电、减少闪烁）
3. **present 成功才 commit**，失败保留可重试状态

### 4.3 失败必须 fail-closed 但不能拖垮 recovery

```c
int rc = epd_init();
if (rc != EPD_OK) {
    fprintf(stderr, "graphics_epd: epd_init failed: %d (%s) ... "
                    "PANEL DISABLED, recovery continues\n", ...);
    return &gr_surf;   /* 仍然返回可绘制的 surface，TWRP 继续启动 */
}
```

> "FAIL CLOSED for the panel, but DO NOT take recovery down with it: TWRP must
> still start so the device stays reachable and diagnosable over adb."

### 4.4 arm / arm_once 机制

`gr_init()` 在返回前会 flip 两次（用于探测），此时**不该真的刷屏**。
inkpalm5 用 `g_armed` / `g_arm_once` 控制：未 arm 时只计数不呈现，
`epd_backend_arm_once()` 后只呈现一次（适合只显示一张 splash 的场景）。

### 4.5 libepdfix.so：LD_PRELOAD 只做"小手术"

`twrp/preload/libepdfix.c` 89 行，做两件事：

1. 拦截 `epd_surface_to_y8`，强制用 `EPD_ROT_TRANSPOSE`（转置旋转）
2. 拦截 `/dev/input/event*` 的 `read`，在 `EV_ABS` 事件里把 X/Y 对调
   （因为屏幕旋转了，触摸轴也要跟着转）

> 这是"不改主程序、只补旋转/触摸轴"的典型手法，成本极低。
> 我们用不上它的触摸部分（Poke5S 触摸正常），但"**用 LD_PRELOAD 做最小
> 手术而不是 fork 整个后端**"这个思路值得借鉴。

### 4.6 与我们的关键差异

| 项 | inkpalm5（全志）| Poke5S（高通 SDE）|
| --- | --- | --- |
| 显示节点 | `/dev/disp` | `/dev/dri/card0` |
| 刷新增量 | ioctl `0x406` UPDATE2 | DRM 原子提交 + plane 属性 |
| 缓冲 | ION + Y8 | DRM dumb buffer / GEM |
| 旋转 | 转置（面板装反）| 正常 |
| 可分层的部分 | surface 管理 / glue / arm 机制 | 同样适用 |
| 不可照搬的部分 | epd.c 的 ioctl 传输层 | — |

---

## 5. 对 Poke5S 的最终结论与行动项

### 5.1 机制结论（三个源交叉验证）

**墨水屏刷新 = DRM plane 上的 `EPDC_UPDATE_PARMS_ADDR` + `EPDC_UPDATE_CNT`
属性 + 原子提交。`/dev/ebc` 的 `0x700c` 只用于全屏事件（如亮屏），不是逐帧路径。**

这一条我们在 Poke5S 上反汇编得到的结论，被 palma2pro 用三种正交手段独立证实。

### 5.2 我们之前为什么失败（现在能精确定位）

1. **主动把 plane 65/68/72 拉进 request** → 内核拒绝 `-7`。
   正解：**只在已存在于 request 的对象上加属性**（palma2pro 的 epdcshim 做法）。
2. **`cnt` 设 1 但数组内容/平面不对** → 内核迭代后什么也不做，返回 0 是假象。
   正解：数组必须是**面板尺寸的全屏 rect**，且 plane 尺寸必须**严格等于面板**。
3. **`flag` 传 0** → 可能不被驱动接受。正解：用 `0x21000`。
4. **`waveform_mode` 传 255** → 越界。正解：2（GC16 全刷）或 12（普通）。
5. **`update_marker` 固定** → 与上一次冲突，面板卡在波形中途变黑。
   正解：每次唯一递增。

### 5.3 行动项（按顺序）

- [ ] **A. 先在 stock 上做只读验证**（不改代码，确认参数）：写一个小工具 dump
      plane 上的 `EPDC_UPDATE_PARMS_ADDR` 指向的内存，抓一次正常滚动/亮屏时的
      真实参数（rect/waveform/flag/marker），把真值记下来。
- [ ] **B. 修正 `graphics_drm.cpp` 的 `epdc_atomic_frame`**：
      - plane 必须选**实际在扫描的那个**（Poke5S 是 plane 49，但 49 不可枚举 →
        需要用 legacy `SetPlane` 拿不到属性；见 §5.4）
      - rect = `{0,0,面板宽,面板高}`
      - `waveform_mode = 2`，`flag = 0x21000`
      - `update_marker` 全局递增
      - `cnt = 1`
- [ ] **C. 若 plane 属性仍不可达，采用 epdcshim 思路**：不改 minui，改为
      在 recovery 里对真正持有 DRM 的进程做 LD_PRELOAD 注入 —— 但 recovery 的
      DRM 是我们自己打开的，所以在**我们自己的代码里直接加属性**等价，不需要
      preload。
- [ ] **D. 复用 inkpalm5 的 glue 结构**：自持 surface + 抑制未变帧 + 成功才
      commit + fail-closed 不拖垮 recovery。

### 5.4 Poke5S 特有的难点（与 palma2pro 不同）

palma2pro 的 composer 每帧都会把**全屏 plane**放进 request，所以 shim 有对象可挂。
**Poke5S 的 recovery 是我们自己写后端，没有 composer**，需要自己构造这个
"全屏 plane 提交"。而：

- plane 49 在扫描，但**不可枚举、无 FB_ID/CRTC_ID 属性**（见 HANDOFF §1.1）
- plane 65/68/72 可枚举，但主动拉进 request 会被 `-7` 拒

**突破口**：palma2pro 的 `docs/11` 指出 `__sde_plane_atomic_update_epdc` 的
尺寸检查用的是 `[x27, #0x1360/0x1364]`（面板宽高）。如果能让内核认为 plane 49
的提交尺寸等于面板尺寸，并且**通过 legacy `drmModeSetPlane` 把 49 作为"已存在
的 plane"提交**（legacy SetPlane 内部会走 atomic 更新钩子），属性就可能挂上去。

这一点需要在设备上验证（见 TODO 的 A 项）。

---

## 5.5 本轮据此做出的代码修改（v105）

基于三个工程的交叉验证，已修改 `patches/0001-*.patch` 中 `graphics_drm.cpp`：

1. **`ebc_refresh()` 参数改为内核验证过的真值**
   - `waveform = 2`（原 255，越界枚举）
   - `update_mode = 1`（原 0）
   - `flags = 0x31000`（原 0，驱动会做 bit16/17/18 测试）
   - `marker` 每次唯一递增（原已是递增，保持）

   来源：palma2pro `ebcrefresh.c` 记录的内核日志
   `SET_EBC_SEND_UPDATE -- magic[1] [x=0 y=0 w=1648 h=824]!flags = 0x31000!`
   配合 `waveform_mode 2, update_mode 1, marker 1`。

2. **`epdc_atomic_frame()` 参数同样改为 `waveform=2 / update_mode=1 / flag=0x21000`**
   （DRM 属性路径用 0x21000，`/dev/ebc` 路径用 0x31000，两者都是被观察到的值）

3. **`epdc_atomic_frame()` 的 rect 改为 EPDC 面板尺寸 1024x758**
   （原来用 CRTC timing 301x769；palma2pro docs/11 证明 EPDC 钩子只接受
   面板尺寸的 plane）

4. **`epdc_atomic_frame()` 内部自行解析 ROI 属性**
   （v87 采纳 waveform fb 后 `epdc_build_modeset` 被跳过，原来的
   `epdc_st.crtc_roi_prop` 可能是 0，导致加了无效属性）

### 未验证部分（设备不在手边）

以上改动**尚未在真机上验证**，因为设备当前不在电脑上。下一次接上设备后
应按 `docs/TODO.md` 的 A 项先做只读参数确认，再刷入观察：

- `dmesg | grep -E "o_g_w|waveform_clean_work"` 是否出现（证明波形管线跑起来）
- `/tmp/recovery.log` 里 `EPDC update plane ... -> 0` 之后屏幕是否变化
- `dmesg | grep -c "buffer_fd is -1"`

---

## 6. 参考文件位置（本地已克隆，未入库）

```
/tmp/palma2pro/               # spavikevik/palma2pro-eos
  ├── THIRD_PARTY.md          # 谱系与致谢
  ├── docs/03-ebc-api.md      # /dev/ebc 完整命令与三次重启教训
  ├── docs/11-epd-update-path.md   # ★ 真正的关卡（尺寸检查、cnt==0）
  ├── docs/12-onyx-sf-lessons.md   # 为什么放弃 Onyx SF
  └── src/epdcshim.c          # ★ LD_PRELOAD 注入实现

/tmp/c69/                     # 7sarus/android_device_onyx_c69
  └── README.md               # 同代设备的相同卡点

/tmp/inkpalm5/                # at10ti0n/inkpalm5-android11
  ├── twrp/overlay/.../graphics_epd.cpp   # ★ minui 后端模板
  ├── twrp/overlay/.../epd/epd_glue.c     # ★ 三条铁律
  └── twrp/preload/libepdfix.c            # LD_PRELOAD 最小手术
```

> 这些是参考工程，**不复制进本仓库**（避免许可混淆）。
> 需要时按上面的 URL 重新 clone。
