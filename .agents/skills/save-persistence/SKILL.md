---
name: save-persistence
description: 设计和验证 OMG 存档、香洲档案（OMG-XIANGZHOU-3）与分区增量的稳定 ID、版本迁移、原子提交与掉电恢复策略，处理短写、并发覆盖和损坏回退。
---

# 持久存档与恢复

## 适用与边界

- **触发条件**：世界/玩家存档格式、版本迁移、增量修改日志、崩溃/掉电原子提交协议与损坏数据加载校验。
- **不适用**：区块流送触发时机交 `world-streaming`；随程序发布的只读数据路径用 [assetPath](../../../engine/platform/filesystem.hpp)，存档路径由持久化层独立管理。
- **按真实载荷选协议**：
  - 香洲玩家档案与捏脸状态：[OMG-XIANGZHOU-3](../../../game/xiangzhou/profile.cpp)（含 v2 迁移与 [档案回归](../../../tests/xiangzhou_profile.cpp)）。
  - 局部步行存档：[OMG-HOME-1](../../../engine/persistence/home_save.cpp)（`--home-state`、同名 `.prev`、布局指纹与门/灯/空气状态，见 [故障回归](../../../tests/home_state.cpp)）。
  - 地表与环境：[Expedition](../../../engine/persistence/planet_state.hpp)、[环境日志](../../../engine/environment/journal.cpp)。
  - 全球配方与城市增量：[OMG-CIV1 配方](../../../engine/settlement/replay.cpp)、[CITY1 增量](../../../engine/settlement/edits.cpp)，核对 [重放约定](../../../docs/REPLAY.md)、[配方测试](../../../tests/replay.cpp) 与 [跨页修改](../../../tests/metro_stream.cpp)。

## 执行流程

1. **定义严格自描述的持久化载荷**：包含槽位、世界 ID、提交修订号、模式版本、生成器版本与基础配置摘要；仅保存稳定实体 ID、时钟、状态、玩家删除墓碑与修改层，严禁落盘 GPU 对象、进程句柄、指针或结构体填充字节。显式固定整数位宽、字节序与数量/深度预算。
2. **一致点冻结与单槽串行提交**：在拥有者一致模拟点捕获 C++23 值快照，同槽串行提交。单文件采用新快照 + 已验证上一代（`.prev`）；多文件先持久化全部负载再发布含版本与校验和的完整清单，确保读取始终落在同一完整修订。
3. **执行 POSIX 原子落盘协议**：在目标目录内独占建临时文件 -> 循环处理短写并查错 -> `fsync` 临时文件 -> 同文件系统原子 `rename` 替换入口 -> `fsync` 父目录；仅在协议完成后回调成功。若 `rename` 后父目录同步失败，将提交标为不确定，重新核对入口与上一代后再允许恢复写入。
4. **单边界校验加载与副本迁移**：加载时先校验槽 ID、大小预算、版本、校验和与依赖引用；`readChanges` 后还须对照实际地块排查消失/重复目标。可读旧版本在副本逐版迁移（如 v2 -> `OMG-XIANGZHOU-3`）并通过校验后按同协议提交，保留原件；未来版本显式拒绝；当前代损坏时回退至已验证上一代并记录恢复代次。
5. **控制编码成本与自动保存节流**：序列化与校验 `S` 字节为 `O(S)` 时间与内存；增量写限流暂存队列并记录保留代磁盘峰值，测量冻结、编码、写盘与 `fsync` 耗时。

## 质量检查与验收

- 运行现有持久化与迁移测试：
  ```bash
  ctest --preset debug --no-tests=error -R '^(xiangzhou[.]profile|HomeState|Replay|MetroStream)'
  ```
- 覆盖正常保存重启、连续保存、槽隔离、旧版迁移、损坏新代回退（含部分尾行 vs 完整坏记录）、未来版本拒绝及可控文件适配器故障注入（短写、磁盘满、权限拒绝、`fsync` 失败、提交边界终止进程）。验证跨区对象与账务无混合修订；仿真的崩溃点与真实掉电条件分别留证。

## 常见错误

- 直接原地覆盖唯一可用存档文件，或把 `std::ostream::flush` 误当作落盘持久化。
- 忽略 `fsync` 父目录或丢弃写/同步错误码。
- 把文件格式版本与生成器版本混为同一字段，或读取未知未来版本后静默覆写。
- 把校验和通过当作不受信输入的边界解析，省略长度/数量上限检查。

## 参考资料

- [步行存档说明](../../../docs/REPLAY.md#局部步行存档)
- [Open Game Skills 的迁移和恢复用例](https://github.com/jammyfu/open-game-skills/blob/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/save-systems/SKILL.md)
- [Awesome Gamedev 的版本迁移记录](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/save-systems/references/versioning-and-migration.md)
- [Linux fsync(2)](https://man7.org/linux/man-pages/man2/fsync.2.html)
- [SQLite 持久提交与崩溃注入思路](https://www.sqlite.org/atomiccommit.html)
