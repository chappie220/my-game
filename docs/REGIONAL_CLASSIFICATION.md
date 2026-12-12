# 从行星数据识别区域

区域分类回答一格土地有什么自然条件，哪些用途受到限制。之后的[行政画像](REGIONAL_PROFILE.md)给出发展倾向，[土地规划](LAND_USE_PLANNING.md)分配面积，最后由局部勘测确定能否开发。输入、单位、分量顺序及评分公式集中在[区域观测表](REGIONS.md)。

## 数据分辨率

| 尺度 | 入口与数据 | 用途 |
|---|---|---|
| 行星 | [等角立方球](PLANET_COORDINATES.md)、`planet::sample` | 球面地址、地形、法线和表层材料权重 |
| 区域 | `PlanningClimate`、`surveyRegion`、`classifySurvey`、`finishSurvey` | 以选定的 L1 至 L6 环境格运行 48 小时，冻结天气、水文、土壤与群落，计算九组分类和容量 |
| 聚落 | `GlobalPlan::local`、`selectSite` | 把发展倾向、道路轴和人口预算交给格内候选地勘测。复核地表和局部环境 |
| 局部地形 | [Grid](../engine/settlement/site.cpp) | 在候选切平面每 2 m 重新采样行星地表，从边缘优先淹没并反向累计汇水面积，估计局部河槽和积涝 |
| 地块与建筑 | `zoneBlocks`、`subdivide`、`construct` | 使用米制路权和街区边界，检查临街面、场地、基础及间距 |

默认 L4 有 1,536 格。每格使用 [25 个基础探针](MULTI_REGION.md)评估陆地面积、可建面积及连通分量。原有 `classifyRegions` 保留为格心对照。普通陆格用可建面积比例折算容量。海格内新发现陆地的容量为可建平方公里数乘以 `(90 + 150 × 水源) × 适宜度² × 水源`，水源不足 0.02 或无可建基础时排除。更改 L 会同时改变环境解算、水系和区域身份。仅更换镜头或近景网格精度不会提高区域气候分辨率。局部排水估计受测区边缘截断，跨区河网和地块级水流之间尚无双向耦合。

## 判读一格

1. [分类器](../engine/settlement/region.cpp)把观测写入 `features`。先查 `excluded`。海洋、冰、重要生境、高洪涝风险和陡坡可直接排除开发。被排除的格仍可带有邻近农业或商贸特征。
2. 对允许开发的格，查看 `terms` 中地形、水源、舒适度、资源、通达性和保护扣分。相加限幅得到 `suitability`。容量随面积、水源与适宜度平方改变。通过环境检查仍可能因容量、人口目标和其他地区的排名而没有中心。
3. 九组分量分别归一化，相邻陆格间做一次同步混合。观察任意方向时，`GlobalPlan::sample(up)` 以单位球弦长除以 `2.5 / 2ᴸ` 得到 d，对 d 小于 1 的格按 `(1−d)² / max(d², 10⁻²⁴)` 加权再归一化。这一查询遍历全表，包含范围内的海格，适合低频判读。它只返回分类权重，不改变硬约束、行政边界或容量。
4. 按相同格号读取 `GlobalPlan::policies` 的四级继承链、来源、模型年份和置信度。该分数描述启发式证据强度。地方名称只影响先验。地质类别来自表层材料，无法据此辨识具体喀斯特洞穴或矿床。季节性来自至日昼长，短期降水和蒸发观测不足以代表多年均值。外部产品接入边界见[地理数据](GEODATA.md)。

## 复核入口

```bash
build/release/omg_civilization inspect > build/atlas.html
build/release/omg_civilization regions > build/regions.csv
ctest --preset release -R '^(Regions|Policy|Studies|GlobalSettlement)\.' --output-on-failure
```

用[检查器](INSPECTOR.md)选取与 CSV 同一格号。CSV 及检查器均可查看九组分类与四级父链。检查器的角度和气温用度及摄氏度，CSV 用弧度及开尔文。区域地址版本与分类版本独立，比较结果时还需记录规划 ID。

GlobalPlan::sample 在单位球上同时混合九组自然特征、发展倾向和建筑参数。子聚落用自己的坐标取样，中心采用本格中心值。行政 ID、保护区及建设禁限条件不做插值。
