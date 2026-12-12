# 全球规划重建与玩家增量

[都市圈](METROPOLITAN.md#独立重建与玩家修改)复用全球人口和种子输入，另用都市 ID 绑定 `CITY1`。面积覆盖与增设中心属于都市参数，需在重放时重新传入。规划修订摘要用于防止跨版复用街景和空间索引。日志只在所有原地块仍存在且身份一致时应用。

[saveRecipe 与 replay](../engine/settlement/replay.hpp) 保存可重放的全球规划输入。文件名由调用者指定，每个文件一次发布。加载会重新运行 [planSettlements](../engine/settlement/global.cpp)，重建 48 小时气候基线、区域画像、用地、人口和交通骨架。存档尺寸只随行政覆盖条目数量增长。读取成本包括一次完整的全球规划。

区域模型版本 3 保留地址版本 1，区域格身份不变，规划 ID、候选位置和局部配置键可能变化。版本 2 配方与失配的旧 `CITY1` 增量会被拒绝，数据原样保留。请保留创建它们的引擎版本与文件，当前没有跨版本自动迁移。取消或失败产生的部分规划有独立身份，不允许写作完整配方。

## 数据边界

- `OMG-CIV1` 使用 ASCII 十进制整数、单空格和 LF。首行依次记录格式标识、区域模型版本、区域地址版本、行政策略版本及局部生成器、配置、环境版本。
- 第二行记录规划 ID、行星 ID、种子、行星生成器、拓扑、半径的 binary64 位模式、区域层级、人口预算和覆盖数量。随后每行一对按格号升序排列的格号与 `Identity` 枚举值。
- 可选的 `population N` 段按格号升序附加 N 组人口预留。总需求包含这些人口。规划 ID 为人口预留使用独立于画像格号的域，避免在共享缓存中取到另一份配方的区域页。没有预留时沿用旧编码及 ID。区域人口与面积单独校验，非法覆盖和过量预留都会被拒绝。
- 读取限普通文件，最多 256 KiB、等级 1 至 6，覆盖数量不超过该等级的格数。读取先用 `planId` 核验全部规划输入，再逐字节比对规范编码。重复、乱序、截断、多余数据、版本和 ID 不符均拒绝。规划 ID 用于识别错误，不提供密码学认证。规则变更时需要提升相应版本。
- 文件不包含运行计时、缓存、桥隧勘测结果、交互状态或 GPU 资源。调取精细桥隧时，调用方按原勘测预算重新运行 `refineTransport`。城镇局部数据用 `plan.local(placeId)` 按需重建，再通过 [readChanges](../engine/settlement/edits.hpp) 以局部配置的 `key()` 匹配独立的 `CITY1` 玩家修改。重建不写玩家日志。

## 发布与故障处理

Linux 上在同目录独占创建临时文件，写完并同步文件后以 `renameat2(RENAME_NOREPLACE)` 发布并同步父目录。目标已存在时操作失败，另存需换新路径。目录同步失败时文件可能已可见，重试前应先检查目标。进程异常退出可能遗留未发布的临时文件，加载只读取指定目标。当前未提供自动多代回退或旧模型迁移。

[Replay 测试](../tests/replay.cpp) 覆盖非默认行星与行政覆盖重建、增量隔离、所有截断前缀、损坏与过期、并发发布和符号链接。未模拟真实掉电。

## 从命令行重建

```sh
build/release/omg_civilization summary --study gx-mixed --save build/example.omg
build/release/omg_civilization inspect --replay build/example.omg > build/example.html
build/release/omg_civilization regions --replay build/example.omg > build/example.csv
build/release/omg_runtime --headless --settlement global --city-plan build/example.omg --frames 60
```

运行时默认显示整球规划。定位固定样区时，取 CSV 对应行的 center 列传给 `--center`。无中心的极寒样区与桥隧剖面用 `--settlement study-polar`、`study-crossing`、`study-pass` 直接查看。存档参数和种子、人口、分辨率覆盖互斥。
