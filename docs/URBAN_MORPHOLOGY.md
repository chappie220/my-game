# 从区域画像到城市肌理

`GlobalPlan::local(id)` 将[区域画像](REGIONAL_PROFILE.md)、土地预算、人口和主要交通走廊写入 `Config::region`。局部布局使用米制东、北坐标，以选中的球面方向建立切平面。区域格给出密度、街区尺度、道路方向偏好与风格分布，路面和地基高程由 [2 m 勘测格](SETTLEMENT.md) 提供。省市名称选择发展偏好，生成器不读取真实城市底图。

## 街网与分区

1. [选址](../engine/settlement/site.cpp) 比较八个双向走廊的坡度、水域和洪涝代价，兼顾与区域干线夹角。香洲和珠海画像在有沿海特征时启用岸线搜索，建成区仍须通过陆地、洪涝和地基检查。
2. [街网](../engine/settlement/roads.cpp) 在主轴上建立主干路，以集散路分片。城镇与城市可逐片选择加密方向、分割位置和深度。农场和村庄按两侧土壤与洪涝差异留田。山地和沿海类型可弯折路网。各段仍按等级检验纵坡、路权与地表。道路与桥隧的尺度差异见[交通网络](ROAD_NETWORK.md)。
3. `polygonize` 提取围合街区。[planNeighborhoods](../engine/settlement/neighborhoods.cpp) 按中心距离、临街等级、坡度和洪涝估计开发强度，识别老街、滨水、山地、住宅、塔楼、公共设施和公园。外围可向真实街道另一侧扩展单面临街用地，后方不补虚构道路。
4. [zoneBlocks](../engine/settlement/zoning.cpp) 在分地块前确定用途。每个 `LocalZone` 保留 ID、父级、街区、边界、面积、子类和依据。`Block::plannedZone` 关联所属区。水面与河槽、保护地和高风险坡地先退出建设。靠外缘、单面临街或低城市化地带降低开发强度，随后按工业、公共绿地、公共设施、商业需求分配合格街区。
5. [subdivide](PARCEL_GENERATION.md) 沿实际街面裁出地块。路权、人行道和路口禁建区先占地，视距与转角约束裁剪整个地块，入口取剩余连续临街段中点。高速公路不提供直接接入，只有开放绿地可以仅靠步道接入。街区越密也不能省略此检查。

高城市化且规模足够时，布局可含两个商业需求中心。商业用地还需可达的沿街面。工业区要求货运街面、适宜地形和区域水电条件，后续街区优先贴近已有园区。重工业与下风向扩大缓冲，冲突住区转为绿带并记录 `constraint` 与 `buffer`。可用空间不足时允许少建。厂房还要通过[独立投运检查](INDUSTRY.md)。

公共花园优先靠近公共、住宅与混合用途中心。局部配额还根据临水、坡度、植被和道路噪声选择滨水绿道、生态廊道、城市森林、口袋公园或社区公园。保护用地与水域同样可禁止建设，统计 `Land::Green` 时只计公共绿地。小测区可能没有公共公园，服务半径覆盖也不计入绿地面积。

## 建筑差异与室内接口

[建筑拟合](../engine/settlement/buildings.cpp) 使用地块身份从区域基底、层数和屋面分布取样。住宅的侧距与前院受海风、阳台、内院偏好影响。塔楼地块面积不足 560 m² 或临街不足 25 m 时先改作普通住宅。即使满足初选，地基稳定性、地下水和邻楼间距仍可能导致降层或拒建。街区子类反映规划意图，实际建筑用途和高度分别读 `Building::use`、`floors` 和 `height`。

气候、风环境、开发强度与文化参数共同影响遮阳、保温、窗格、阳台、坡顶和内院。调用 [envelope(building, utilities)](ENVELOPE.md) 可按稳定建筑 ID 取得实际基底、朝向、入口、逐层内外轮廓、内院孔洞、窗面、结构类型和四网接户端。应使用同一快照的建筑与管网。楼层边界供 Phase 7 分室使用，当前空气区仍由[市政接口](INFRASTRUCTURE.md)按楼层粗估。

## 复现与尺度

```bash
build/release/omg_civilization study xiangzhou build/xiangzhou
build/release/omg_runtime --settlement study-xiangzhou --city-view skyline
build/release/omg_runtime --settlement study-xiangzhou --orthographic --layers 248
ctest --preset release -R '^(CityMorphology|CityLots|Zoning|Envelope|Industry)\.' --output-on-failure
```

`zones.csv` 可按用途汇总面积并查询缓冲来源，`buildings.csv` 记录建筑与地块身份、层数、朝向、门窗和接户数量。与 `gx-hills`、`delta`、`north` 对照时，同时比较规划配置、地形和可建地。各样区人口预算可能不同。局部测区只代表选中的一片街区群，无法证明整座城市已连续建成。消防净空、疏散和现实规划规范尚未做工程验算。
