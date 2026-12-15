---
name: procedural-city
description: 生成和诊断 OMG 全球聚落、都市圈、多中心路网、街区地块、建筑外壳入户及城乡过渡。用于核对跨块连通、实际建成面积、区域参考数据与人口就业容量。
---

# 聚落、都市圈与道路

## 适用与边界

- **触发条件**：全球聚落选址、区域与都市圈规划、跨区走廊与公路线形、街区地块细分、建筑外壳/入户步道及城乡农业与公共设施容量核算。
- **不适用**：球面度量误差补 `planetary-generation`，分页换出跳变交 `world-streaming`，物理扫掠碰撞交 `physics-simulation`，NPC 个体雇佣与交易交经济/NPC 系统。
- **按异常层级选真实入口**：
  - 全球/区域缺城：[全局分配](../../../engine/settlement/global.cpp)、[区域画像](../../../engine/settlement/region.hpp)。
  - 单样区选址/道路/田块：[局部模型](../../../engine/settlement/model.hpp)、[街区道路](../../../engine/settlement/roads.cpp)、[耕地](../../../engine/settlement/fields.cpp)、[AccessNetwork](../../../engine/settlement/access.hpp)。
  - 都市圈跨块规模与形态：详读 [都市圈工作流](references/metropolitan.md)。
  - 街面入户与建筑室内：沿同一建筑 ID 追踪 [建筑外壳](../../../docs/ENVELOPE.md)、[平面生成](../../../engine/settlement/interior.cpp)、[真实步道](../../../engine/settlement/approach.hpp) 与 [室内步行](../../../docs/INTERIORS.md)。

## 执行流程

1. **锁定规划输入与上下游一致源**：固定种子、生成器版本、区域层级、人口与覆盖项，记录中心 ID 与父子关系；严格区分全球用地预算、地方勘测、实际路网与可见网格，确认生成器与运行时读取同一份规划。
2. **多约束选址与用地互斥**：选址对照水源、坡度、洪水、保护地、土壤与可达性并保留不可行候选原因；新增铺装须检查既有建筑、田块、河岸与设施并核算灌溉与道路占地。
3. **复用跨区端口与有向拓扑寻路**：沿 [跨区走廊](../../../engine/settlement/corridors.cpp)、[桥隧勘测](../../../engine/settlement/traversal.cpp) 与 [公路线形](../../../engine/settlement/highway.cpp) 复用端口，区分平交、立交与受控匝道。A* 按实际允许边扩展，转向代价依赖入射方向时把方向纳入状态；存在零成本交接边时核验下界或改用 Dijkstra，平滑线形后复测纵坡、净空与出入口。
4. **沿临街边生成街区与核算容量**：检查角地退界、独立入口、建筑越界与重叠，同时验证货车与步行可达性；入户复现须保留场景、种子、环数与楼号，分别记录无净空外壳、入口高差过大与路径受阻。按所有者分别报告人口/就业/公共服务容量与实际分配。

## 质量检查与验收

- 从仓库根目录构建 `release` 后运行核心聚落与都市圈回归：
  ```bash
  cmake --preset release && cmake --build --preset release --target omg_settlement_tests
  ctest --preset release --no-tests=error -R '^(GlobalSettlement|RegionalStream|MultiRegion|Highway|CityRoads|CityLots|Access|Metro[^.]*)[.]'
  ```
- 保存最小失败种子、阻断段 ID、纵坡与生成时序，覆盖逆序重建、断路、缺地与过河；都市圈专项导出/图集/GPU 验证按 [都市圈工作流](references/metropolitan.md) 与 [测试工程](../testing-engineering/SKILL.md) 执行。

## 常见错误

- 把服务半径、行政区面积或预算当作实际建成区边界。
- 用局部生成器向外加圈代替跨区规划，或连接仅在俯视图二维相交而高程错层的道路。
- 把规划就业/人口容量直接计为实际在场 NPC，或按最近区域编号生硬切换整片建筑风貌。

## 参考资料

- [聚落接口](../../../docs/SETTLEMENT.md)
- [跨区生成](../../../docs/MULTI_REGION.md)
- [地块生成](../../../docs/PARCEL_GENERATION.md)
- [MapGenerator 路网流线](https://github.com/ProbableTrain/MapGenerator/blob/f487e4cee321d105d5b0e14258363fa8b4d004ef/src/ts/impl/streamlines.ts)
- [MapGenerator 交叉节点](https://github.com/ProbableTrain/MapGenerator/blob/f487e4cee321d105d5b0e14258363fa8b4d004ef/src/ts/impl/graph.ts)
