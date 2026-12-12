---
name: procedural-city
description: 生成和诊断 OMG 全球聚落、都市圈、多中心路网、街区地块及城乡过渡。用于核对跨块连通、实际建成面积、区域参考数据和人口就业容量。
---

# 聚落、都市圈与道路

## 适用范围

先定位哪一层结果异常。世界中缺少城市从 [全局分配](../../../engine/settlement/global.cpp) 与 [区域画像](../../../engine/settlement/region.hpp) 查起。单个样区的选址、道路与楼田关系看 [局部模型](../../../engine/settlement/model.hpp)、[街区道路](../../../engine/settlement/roads.cpp) 与 [耕地](../../../engine/settlement/fields.cpp)。城市跨块、规模、实际建筑形态和密度过渡使用 [都市圈工作流](references/metropolitan.md)。道路查询从 [AccessNetwork](../../../engine/settlement/access.hpp) 追到真实端口。

从街面进屋时按[建筑外壳](../../../docs/ENVELOPE.md)、[平面生成](../../../engine/settlement/interior.cpp)、[真实步道](../../../engine/settlement/approach.hpp)和[室内步行](../../../docs/INTERIORS.md)追踪同一建筑 ID。带中庭或无净空的外壳、无选址、入口高差过大和真实路径受阻要分别记录。复现时保留场景、种子、环数和楼号，核对步道两侧裸地及首阶。

## 工作流程

1. 固定种子、生成器版本、区域层级、人口与覆盖项，记下中心 ID 及父子关系。区分全球用地预算、地方勘测结果、实际道路与可见网格。核查生产者与运行时是否读到同一份规划。
2. 选址对照水源、坡度、洪水、受保护地、土壤和可达性。保留不可行的候选及原因。新增铺装检查已有建筑、田块、河岸与公共设施，核算灌溉和道路占地。
3. 沿 [跨区走廊](../../../engine/settlement/corridors.cpp)、[桥隧勘测](../../../engine/settlement/traversal.cpp) 和 [公路线形](../../../engine/settlement/highway.cpp) 复用端口。分清平交、立交和受控匝道。A* 按实际允许的边扩展，转向代价依赖入射方向时把方向纳入状态。对零成本交接边核验启发式下界，必要时用 Dijkstra。平滑线形后复测纵坡、净空和出入口。
4. 让街区和地块沿实际临街边生成。检查角地退界、独立入口、建筑越界和重叠。为工厂验证货车路径，为居民验证步行连通。按所有者结算人口、就业和公共服务，分别报容量和实际分配。

## 质量检查与验收

从根目录配置并构建 release 后运行相关组。图形证据见 [测试工程](../testing-engineering/SKILL.md)。保存最小失败种子、阻断段 ID、坡度和生成时序，覆盖逆序重建、断路、缺地与过河。

    ctest --preset release --no-tests=error -R '^(GlobalSettlement|RegionalStream|MultiRegion|Highway|CityRoads|CityLots|Access|Metro[^.]*)[.]'

## 常见错误

把选址服务半径当建成边界，用局部生成器加圈代替跨区规划，连接仅在俯视图相交的道路，把容量计为实际 NPC，按最近区域编号整片替换外观。

## 参考

[聚落接口](../../../docs/SETTLEMENT.md) · [跨区生成](../../../docs/MULTI_REGION.md) · [地块](../../../docs/PARCEL_GENERATION.md) · [MapGenerator 路网流线](https://github.com/ProbableTrain/MapGenerator/blob/f487e4cee321d105d5b0e14258363fa8b4d004ef/src/ts/impl/streamlines.ts) · [交叉节点](https://github.com/ProbableTrain/MapGenerator/blob/f487e4cee321d105d5b0e14258363fa8b4d004ef/src/ts/impl/graph.ts)
