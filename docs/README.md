# 文档索引

本目录下的文档用于交接和后续开发。

| 文档 | 内容 |
| --- | --- |
| [HANDOFF.md](HANDOFF.md) | **先读这个**。当前进度、已修复的缺陷、剩余工作、救援流程、最短上手路径 |
| [DISPLAY-NOTES.md](DISPLAY-NOTES.md) | 显示链技术细节：EPDC ioctl、plane 属性、原子提交条件、显存几何、排查命令 |
| [DECRYPT-NOTES.md](DECRYPT-NOTES.md) | FBEv2 解密链：加密参数、断点、qseecom 时序问题、修法建议 |
| [BUILD-ENV.md](BUILD-ENV.md) | 从零搭环境：系统依赖、repo 同步、构建、常见错误 |
| [TODO.md](TODO.md) | **可勾选的剩余工作清单**，含验证记录模板 |
| [EXTERNAL-REFS.md](EXTERNAL-REFS.md) | **外部参考工程研究**（palma2pro / c69 / inkpalm5），刷新机制与 v105 改动依据 |

---

## 当前状态速查

- 代码版本标记：`POKEFIX-drm-select-v105`
- 构建：`./build-orangefox.sh` → 可出镜像、可刷入
- 显示：DSI/CRTC/encoder/connector 拓扑已与出厂一致；**面板出图未达成**，
  卡在 `buffer_fd` 登记（详见 HANDOFF §3.3）
- 解密：`/metadata` 可挂；**`/data` 未解开**，卡在 keymaster 可用性
  （详见 DECRYPT-NOTES §3）
- 救援：EDL（9008）可用，见 HANDOFF §6

## 改代码的规矩

1. **不要直接改 `.build/fox_11/`**，那是构建时被 patch 覆盖的目标树。
2. 所有源码改动写进 `patches/*.patch`，`build-orangefox.sh` 会自动反向重放。
3. 改完重新生成 patch 并验证可反向应用（HANDOFF §2.4）。
4. 提交前确认没有 `.build/`、`*.img`、`*.zip`、`original/` 混入。
