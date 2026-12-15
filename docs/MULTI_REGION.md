# 从整球勘测到多区域落地

## 复现

在仓库根目录构建 Release。交互模式下，左右方向键在本次生成的候选行程中切换，回车选取距镜头地心方向最近的聚落，空格升回全球高度。滚轮缩放。数字键 0 至 6 切换规划图层。指定帧数的采集不会响应聚落切换按键。

```bash
cmake --preset release
cmake --build --preset release
build/release/omg_runtime --settlement global
build/release/omg_runtime --planet --world-layer 5
build/release/omg_runtime --headless --planet --route settlements --frames 74 --validation --capture build/journey.ppm
build/release/omg_runtime --planet --center 13079924674791186456
build/release/omg_civilization atlas build/world
build/release/omg_civilization atlas build/paused --defer-region 1394
build/release/omg_civilization summary --region-level 6
```

图集目录必须新建或为空。浏览器直接打开其中的 `index.html`，可按格号或区域 ID 查找，也可点击世界地图。表里的 64 位 ID 应按字符串读取。用 `--planet --terrain-only` 运行纯地形对照。用 `--settlement global --center ID` 单独打开目标。无检查图层和旧增量的主城市采用[都市视图](METROPOLITAN.md)。局部检查器使用 `--layers` 或 `--city-edits`。对任意聚落显式启用都市生成时用 `--settlement metro --center ID`。交互飞行可以半途改向。自动行程每 12 个已显示帧切站，优先选择不同陆块的城市、城镇、村庄、农场和一处独立耕地，按实际世界可用候选缩短行程。有限帧巡览的截图取最后一个已显示帧，默认世界取 64 帧可看到独立耕地。其他场景仍截取首个就绪帧。

![默认世界的 Vulkan 行星视图](images/multi-region/world.png)

下表链接打开从导出 SVG 渲染的预览，交互查询需使用命令行生成的原始图集。

| 数字键 | 离线文件预览 | 看什么 |
|---|---|---|
| 0 | — | 行星综合显示，叠加农业、交通与聚落 |
| 1 | [settlements.svg](images/multi-region/settlements.png) | 全部聚落，实机青绿色和紫色区分港口和工业职能 |
| 2 | [land.svg](images/multi-region/land.png) | 全球用途概要，实机高度 100 至 900 km 显示可分辨的用地多边形 |
| 3 | [urban-rural.svg](images/multi-region/urban-rural.png) | 按规模区分城市、城镇、乡村、农场 |
| 4 | [agriculture.svg](images/multi-region/agriculture.png) | 农业占比、作物倾向与农场 |
| 5 | [roads.svg](images/multi-region/roads.png) | 高速、区域道路与乡村支线 |
| 6 | [status.svg](images/multi-region/status.png) | 已分类、不可建、无聚落和未完成区域。实机另标加载中、失败和重试 |

离线地图以经纬度投影，极区有拉伸，跨日界线的路段分开绘制。面积以球面数值为准。格级状态和原因在 `regions.csv`，人口、功能、父级及服务半径在 `places.csv`。检查 `classified` 和 `state` 后再看 `excluded`、`reason`、`usable_mask` 和土地面积。可建且无人可能来自人口预算、低评分或农业服务分工。被取消的格会显示未分类、零样本，不进入局部细化。去掉 `--defer-region` 重建完整世界。部分规划不能写为完整存档。

### 实际巡览回读

| 区域 1394，服务中心 | 区域 393，另一陆块 |
|---|---|
| ![38 条街网边和 17 栋建筑](images/multi-region/journey.png) | ![72 条街网边和 88 栋建筑](images/multi-region/peer.png) |

[区域 1142 的独立农田](images/multi-region/fields.png)有 9 个田块，无城市建筑。图中是局部地貌和种植区，田块只占部分画面。以上 PNG 由 Vulkan 回读的 PPM 无损转码。

## 单城现象的根因

基线 `9b633c0` 的种子 74821 在 L4 已得到 1,536 格、569 个中心、521 条走廊。实际启动日志只请求中心 13006257702052485203。旧的 [SettlementView](../game/runtime/settlement_view.cpp) 通过 `c.center.value_or(plan.centers.front().id)` 取一个目标，然后为该目标发布局部快照。独立的 [行星会话](../game/runtime/planet_session.cpp) 只消费地形和环境。即使离线规划覆盖全球，玩家移动也不会切换聚落。

| 排查项 | 结果与改动 |
|---|---|
| 1 单一候选、4 首城提前结束、5 单一区域 | 旧规划已有多个中心，默认查看入口只订阅一个。现在行星会话持有完整规划及多个区域订阅 |
| 2 只处理活动瓦片、3 固定半径、10 单一坐标系 | 旧地形流送随相机更新，独立测区只画一片切平面。现在全球代理按球面定位，近景按实际场址建立切平面，提交时转换到相机相对坐标 |
| 6 陆地扫描、7 阈值 | 原来每格只看格心，海岸或岛屿会漏判。增加子格地表采样、候选基础检查和面积折算，保留洪涝、冰盖和生境否决 |
| 8 单例、9 边界丢任务 | 没有找到会锁住其他格的全局生成标志。原单个流送器更新目标会替换待处理请求。现在每个活动区域独立持有订阅，跨格共用稳定端口，退订只作用于自己的句柄 |

## 规划和局部生成

1. [勘测](../engine/settlement/survey.cpp)遍历六个面每一格。每格以 16 等分坐标的 2、5、8、11、14 组成 25 个地表探针，另外采样陆点间的边界。分开记录陆地和可建位图，按子格球面面积汇总。格间用对边和翻转匹配连通分量，最小规范探针派生陆块 ID。同一格可含多个独立陆块。海岸、河谷、平原、山地、湖区是可共存的观测。
2. [画像](REGIONAL_CLASSIFICATION.md)复用 48 小时环境基线。海格发现陆地时重新采地形，淡水取降水、土壤和切蚀线索，禁用海格地下水。内陆允许在同一流域格中比较可建基础，沿海与河谷保留水文锚点并复核锚点自身可建性。独立替换一格后重新联通并从原始观测做一次混合，避免多次重算抹平差异。
3. [人口](GLOBAL_SETTLEMENT.md)与[用地](LAND_USE_PLANNING.md)先计算承载力和预留面积。主聚落与乡村候选的服务范围限制在所属球面格内，候选间检查距离、留白和通路。聚落的规模与港口、工业等职能分别编码。全球只保存统计人口、建筑代理和边界，不创建建筑实体。
4. [交通](ROAD_NETWORK.md)按地形、用地和生态代价寻找可行连接。无中心生产区可沿最短路树引入市场支线。跨格走廊的两侧引用同一端口和 ID，每条支路只由一侧持有。若百万级中心没有任何区域道路，则将未服务候选的聚落上限压到百万以下，重分人口、重算路网，保留自然容量。最终再按路权核算农用地和城镇用地。
5. [区域流送](REGIONAL_STREAM.md)使用同一规划和交通图索引。高空批量绘制可见代理。近景只生成当前焦点的道路、地块、楼体、植被和田块。通过 `--planet --center ID` 可直接访问任意聚落，回访沿用精确场址。跨区时按真实区域重新选择地表与画像。

## 并行和恢复

[GenerationQueue](../engine/settlement/generation_queue.cpp) 按优先级和规范格序取任务，分别记录身份、阶段、依赖位、等待、运行、完成、失败、取消、尝试次数与错误。阶段依次为勘测、分类、农业评分、候选、用地、线路勘测、路权结算、聚落细分。任务在各自的槽位写入，陆块归并、容量分配、图搜索和最终拼接按固定顺序。常规入口默认 4 个工作线程，已在任务线程内时内联执行，避免嵌套等待。

失败默认重试一次，取消在任务边界生效。队列的 `resume` 只恢复失败或取消的格，重过阶段时保留已完成依赖。若后期失败已影响共享人口或端口，丢弃临时结果并带排除集合重新做全球结算。失败信息保留，部分规划另派生 ID。运行时局部任务独立重试，过期修改层只阻断该请求。重启进程通过[存档配方](REPLAY.md)重建，未将工作线程执行栈或队列进度写盘。

## 精度和限制

- 全覆盖指选定分辨率下全部格及探针都参与。小于探针间距的岛屿、海峡和微地形仍会漏检。水系和气候没有升到街道精度。区域多边形是面积分配，局部还需 2 m 网格复核。每格最多一个区域中心。
- 道路连续性按区域图、端口与局部路段验证。海域、陡坡和保护区可能分割网络。没有跨洋公路，也没有将每条战略走廊全长铺设为可驾驶网格。桥隧是[游戏级勘测](HIGHWAY_TUNNEL.md)。
- 进入主城市时，统一规划核算全域容量，近景只细化附近街坊。传统城镇和乡村落地仍展示代表测区。相机自动查询的精确场址缓存在本次会话内。不同区域的规划不会复制玩家改动，旧模型配方和旧地块键没有自动迁移。

## 行星可玩街区

统一可玩入口为 `--planet --play`。不指定场景时仍打开参考场景，便于图形回归。以下命令从仓库根目录运行。

```bash
build/release/omg_runtime --planet --play --world-save build/my-world
build/release/omg_runtime --planet --play --character-creator --ai-effort low
build/release/omg_runtime --planet --play --ai-effort low --world-state build/expedition --home-state build/resident
build/release/omg_runtime --planet --play --headless --route unified-handoff --frames 3 --validation --ai-effort low --capture-sequence build/flight-street-flight
build/release/omg_runtime --planet --play --headless --xiangzhou-view roam --frames 1 --validation --capture build/road.ppm
build/release/omg_runtime --planet --play --headless --xiangzhou-view survey-home --frames 2 --validation --capture build/indoor.ppm
```

- 新世界中，普通 `--planet` 从飞行开始，按 G 请求街区，也可在有合适街道的常驻测区降至 45 米以下。`--planet --play` 默认落到人口最多的聚落。启用单槽存档后重新运行同一命令会恢复上次退出时的飞行、步行、驾驶或室内状态。
- WASD 步行或驾驶，Shift 跑步，空格刹车，V 切换视角，E 交互或上下车，F 操作门锁，J 切换任务，C 编辑角色，O 从当前位置起飞至 65 米。驾驶或编辑角色期间无法起飞。沿道路驶出街区后可继续沿实测路网行驶。在可进入的实测建筑内，瞄准可开启的窗户按 E 切换通风，`--no-hud` 隐藏读数。
- `--world-save` 要求父目录已存在，正常退出写入主文件并保留上一代 `.prev`。不要与 `--world-state`、`--home-state`、`--environment-log`、`--center` 或纯地形模式合用。首次启动可以用 `--environment` 指定起始小时，用 `--weather-speed` 设置每秒推进的气象小时数。读取旧世界时应使用相同的种子和规划配置。
- 无头回放需使用新槽或省略存档选项。`unified-handoff` 至少三帧，依次回读整球、街区和 65 米起飞。序列目录必须尚不存在。新增 `roam` 与 `survey-home` 在默认世界验证驶过路口及进入实测住宅。原有 `street`、`drive`、`quest`、`audit`、`aerial` 和创建器机位继续可用。更多操作见[香洲玩法](XIANGZHOU_PLAYABLE.md)。
