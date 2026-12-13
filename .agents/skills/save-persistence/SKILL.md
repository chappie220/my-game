---
name: save-persistence
description: 设计 OMG 存档和分区增量的稳定 ID、版本迁移、一致性提交及恢复策略，处理掉电、并发写入和损坏数据。
---

# 持久存档与恢复

## 使用场景和约束

适用于世界版本、玩家进度、分区修改、写盘失败恢复、迁移旧存档和加载校验。流送触发时机见 [world-streaming](../world-streaming/SKILL.md)，资源目录定位 [assetPath](../../../engine/platform/filesystem.hpp) 用于随程序发布的只读数据，存档路径由持久化系统单独管理。C++23 捕获值类型快照，Linux 文件系统操作封装在平台层。

按实际载荷选择协议。地表访问记录用 [Expedition](../../../engine/persistence/planet_state.hpp)，环境历史用 [环境日志](../../../engine/environment/journal.cpp)，重建全球规划用 [OMG-CIV1 配方](../../../engine/settlement/replay.cpp)，玩家改色与拆除用 [CITY1 增量](../../../engine/settlement/edits.cpp)。核查 [重放约定](../../../docs/REPLAY.md) 以及生成输入是否完整编码。日志 base、递增 revision 和地块键分别校验。`readChanges` 成功后还要对照实际地块，查找消失或重复的目标。迁移先写新路径，冲突保留原件。用 [配方测试](../../../tests/replay.cpp) 与 [跨页修改](../../../tests/metro_stream.cpp) 复测，区分部分尾行和完整坏记录。

局部步行用 [OMG-HOME-1](../../../engine/persistence/home_save.cpp) 和 `--home-state`。保留文件名、同名 `.prev`、测区请求键和初始时刻。先验修订号、来源校验值、布局指纹和可站位置，再看门的实际行程、停靠角、反锁状态、灯窗与空气。参照 [步行存档说明](../../../docs/REPLAY.md#局部步行存档) 与 [故障回归](../../../tests/home_state.cpp)，覆盖半途存盘、旧布局、截断回退、并发覆盖和失败后原件未变。

## 工作流程和实现

1. 定义存档的槽、世界 ID、提交修订号、记录类型与大小、模式版本、生成器版本和基础配置摘要。保存稳定实体 ID、引用、必要时钟和状态及世界修改层。排除 GPU 资源、进程局部句柄、地址、原生结构体填充字节。根据格式确定整数宽度、字节序、数量和深度限制。玩家删除使用删除记录保证卸载重载后对象不会复生。
2. 在拥有者一致的模拟点冻结快照，对同一槽串行提交。单文件初版可用一个快照文件加已验证且已持久化的上一代。多文件依赖需要发布一次完整清单，清单包含预期版本和各负载校验值。进入清单的文件先持久化，再发布清单。每次读取完整且校验通过的同一修订。
3. 同一目标目录内独占创建临时文件，循环处理短写并检查写入错误。在保留上一有效代的前提下，同步新负载，同文件系统原子替换入口，最后同步父目录。成功回调延后到落盘协议完成。替换入口后父目录同步失败时，把提交结果标记为不确定，重新检查入口与上一有效代后再恢复写入。进程异常恢复和掉电恢复分别取证。
4. 加载先验证槽 ID、预算、版本、完整性和依赖引用。对可读的旧版本，在副本逐版转换，通过验证后才按相同协议提交。保留原数据以便恢复。遇到未来版本返回明确的不支持状态。文件损坏时在同槽回退到可验证的上一代，记录恢复代次。
5. 序列化和校验 S 字节一般需要 O(S) 时间。整快照内存 O(S)。按区增量写时限制暂存与写队列，记录保留代的磁盘峰值。后台可并行编码互不冲突的数据，发布点串行。测量冻结快照、编码、写盘和同步耗时，给自动保存设节流和可见错误状态。

## 质量检查和验收

执行正常保存并退出重启，连续保存，槽隔离，旧版迁移，损坏新代回退，以及未来版本拒绝。用可控文件适配器注入短写、空间不足、拒绝访问、同步出错，或在每个提交边界停止子进程，再重新加载。每次恢复得到同一完整旧代或新代，确保跨区迁移对象和账务快照没有混合修订。在目标 CachyOS 文件系统重复实测。仿真的崩溃点覆盖记录与实际掉电条件分别说明。

## 常见错误

写回唯一可用文件。把流的 flush 当落盘。忽略父目录同步或错误码。把生成器版本和文件版本混作同一个字段。读取未知版本后再次保存覆盖。将校验和当成不受信输入的解析边界。

## 参考

[Open Game Skills 的迁移和恢复用例](https://github.com/jammyfu/open-game-skills/blob/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/save-systems/SKILL.md)。[Awesome Gamedev 的版本迁移记录](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/save-systems/references/versioning-and-migration.md)。[Linux fsync(2)](https://man7.org/linux/man-pages/man2/fsync.2.html)。[SQLite 持久提交与崩溃注入思路](https://www.sqlite.org/atomiccommit.html)。
