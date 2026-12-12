# OMG-CIV-001 全球聚落验收

2026-12-12，目标仓库 `chappie220/my-game`，本地分支 `codex/phase6-procedural-settlement`。基线 `2d9514e` 已有 Phase 6 单城实现，`main` 的 `565e398` 为其祖先。代码候选 `c7e6c897d9e77dd0e04d8a99a9e2700d37d1587d092817bbf532d47ee53eb9db`。文档、任务卡与回读另存。未合并、未推送。

## 分工和输入

- studio-cto 负责共享契约、人口排序和容量封顶、用地预算、球面连续采样、局部作业、渲染接入、CLI 和集成回归。接口起点 `ebd9818`。
- terrain-climate-engineer 提交 `641e444` 的环境分类，procedural-city-engineer 提交 `ef6619d` 的走廊，environment-engineer 提交 `68070ea` 的田块，tools-editor-engineer 提交 `6ff840f` 的地图。独立 Worktree 分别为 `civ-region`、`civ-network`、`civ-farms`、`civ-map`。接收文件后将交通类型定为 TransportNetwork，避开市政 Network。分类快照改为只读共享。
- 现有地质接口只有表层材质权重，水文有粗格接收关系。季节指标取轨道昼长差，气象先验预演两日。物质来源和保护权重为估计。见[画像判读](../../docs/REGIONS.md)。

## 本机自测

CachyOS，x86_64，i7-6800K，6 核 12 线程，约 31 GiB RAM，Clang 23.1.5，SDL 3.4.22，Vulkan 1.3 运行时。探测到 GTX 1050 Ti 和 llvmpipe。此次图形路径选用 GTX 1050 Ti，驱动 580.196.07，API 1.4.312。未使用其他设备作为本次图形验收证据。环境清单在 `build/civ/probe.txt`。

```bash
cmake --preset debug -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset debug
ctest --preset debug -j3 --output-on-failure
cmake --preset release
cmake --build --preset release
ctest --preset release -j3 --output-on-failure
for suite in asan tsan; do
  cmake --preset "$suite"
  cmake --build --preset "$suite" --target omg_settlement_tests
  ctest --preset "$suite" -j3 -R '^(GlobalSettlement|Regions|Cultivation|Corridors)\.' --output-on-failure
done
git diff --check 2d9514e c7e6c89
build/release/omg_civilization audit >build/audit.csv
```

| 口径 | 结果 |
|---|---|
| Debug | 110/110，包含 SDL 输入、Vulkan 图形、环境、行星、聚落 5 项桌面测试 |
| Release | 106/106，包含环境年模拟及全球导出 |
| ASan + UBSan | 新增四组 18/18 |
| TSan | 相同四组 18/18 |
| 静态 | 候选差异空白检查通过，编译日志无新增编译器警告 |
| 全量局部审计 | 569/569 个中心生成道路、街区和建筑。四个 Worker 并行，保留 CSV 行，逐任务释放快照 |

构建与测试原始输出位于本机 `build/civ/*-final-{build,test}.log`，审计见 `build/civ/audit.csv` 和 `audit-errors.log`。CTests 统计按 CTest 条目，未将内嵌的多个 GoogleTest 重复加总。审计只申请 Streets、Neighborhoods、Lots、Buildings，延后铺装，不为全部中心创建 GPU 网格或市政模型。

## 默认种子 74821 的结果

L4 共 1,536 格，752 格海洋、84 格冰盖、120 格坡度超限，580 格通过环境限制，569 格分得人口。人口 300,000,000，未安置数为零。7 个 Megacity、36 个 LargeCity、94 个 MediumCity、190 个 SmallCity、242 个 Town。本组没有 Village，其他人口目标与种子覆盖此档。最大中心 26,039,447 人。规划走廊 522 段，含跨面 30 段、候选桥 17 段。高速 163、主干 171、集散 169、支路 19。地形分隔后共有 49 个含中心的连通分量，保留孤立中心。跨分量未生成渡运或人为连线。

全量测区共 21,689 条街道边、13,598 个街区或外侧街面、46,535 栋建筑。399 个中心实际生成田块，13,396 块合计 10,643,296 m²，日灌溉需求约 2,002 万 L。未种植的测区可能受水量、土壤、坡度、保留用地、连续可用面积或作物限制。区域耕地预算与测区播种面积分开统计。

## 失败样本与修正

1. `f28ac9c` 初筛有 5 个格子 49 次全拒，按坡度最高的 45 个中心展开时有 9 个失败，含空路网、无街区和空楼群。改为同格分圈勘测，优先连续缓坡。区域 555 在这一轮仍只有 5 条边和零街区。详细生成随后增加施工复核，排除无解点并对所有层使用相同的选择顺序。单街区 ID 错误仍直接报告。
2. `cd3f586` 的 569 个中心已能建设，但为寻找平地跑到格子远端。优先尝试邻近合格点后，最终全量审计的格心到场址球面距离中位数由 325.9 m 降至 323.9 m，P95 由 210.48 km 降至 6.54 km，最大值由 304.64 km 降至 117.92 km。仍有 5 个中心超过 10 km，最远为区域 13。原最远点区域 1436 现为 3.21 km。代价是部分地形可建空间减少，建筑总数从 49,652 降到 46,535。两轮均有 569 个非空测区。全量统计含道路重试，区别于初筛距离。旧候选试验期间的全球增量不作为发布存档，使用最终版本重建。原固定测区的 CITY1 键保持不变。
3. 默认最大中心的容量数字只对应四圈局部街区。该区供水 28.26/129.90 m³/h、电力 2410/5904 kW，存在未满足需求，不能把市政容量当作完整都市服务能力。

## 独立测试

test-engineer 在 `build/civ/qa/check` 对最终 SHA 的归档复核 143 项摘要，执行 Release 独立构建，`ctest --preset release -I 1,55 --output-on-failure -j2` 为 55/55，另行验证 `civilization.export` 1/1。独立 C++ 探针覆盖 70 组世界定义、层级 1 至 6、人口 0 至 10¹²、半径边界、511 段跨面走廊、ID/权重、分量与森林、人口与面积守恒。全部通过。

569 个中心的初选均在原格，P95 为 4.67 km，最大 9.56 km。128 次局部检查含 110 次选址、18 次延后铺装的全层请求。高坡前 45 处和上一版受限场址 17 处均有建筑，两组可重叠。5 个中心按正序、反序、缓存淘汰、并发、单街区提取、拆除重载和异档拒绝复测。5 组 CSV 与 SVG 身份一致，7 个非法参数用例被拒绝。原始结论在 `independent.log` 和同目录各项日志。

## 独立审查

independent-code-reviewer 首轮指出局部请求重复预演整球气候、外部可传入未归一化建筑概率。两项修复后对 `cd3f586` 和最终 `c7e6c89` 只读复核通过。范围含快照所有权、身份与存档、受限重试、公开选项、地图导出和并发审计。未发现阻塞项。性能对比见[性能记录](../../docs/PERFORMANCE.md)。

## 运行和目视

```bash
build/release/omg_runtime --settlement global --validation --frames 5 --capture build/global.ppm
build/release/omg_runtime --settlement global --center 1810868530398452754 --orthographic --layers 64 --validation --frames 5 --capture build/town.ppm
build/release/omg_runtime --settlement global --seed 0 --region-level 3 --population 500000 --center 1352963008711160736 --validation --frames 5 --capture build/farm.ppm
```

三组均以 960×640 呈现，核心和同步验证开启，无 Vulkan 验证报错。回读与[说明页](../../docs/CIVILIZATION.md)所用 PNG 逐字节复核。默认最大中心见河槽留白和两侧农田，176 栋、101 块田。区域 555 重试后出现连通街区和外侧地块，53 栋、零田块。种子 0 的村落有低层屋顶和分开的田埂，26 栋、18 块田。农田按地表网格着色，边缘较规则，河槽仍有锯齿。离线地图目视确认海陆、耕地分级、聚落和跨面走廊。没有验证跨城驾驶、作物生长、长时供需或整座都市渲染。

## 工程资料检查

`python3 tools/validate_studio.py --codex --codex-roles` 识别 21 个项目技能、22 个角色和 20 个任务，退出码 0。客户端另报告插件图标相对路径警告，未影响项目技能发现。`python3 -B -m unittest discover -s tests -p test_studio.py` 通过 10 项检查。对本轮涉及的 10 份说明文档核实了 109 个本地文件链接。
