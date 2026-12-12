# Phase 6 地表聚落

本页主要说明局部街区、固定场址与工程测区。要查看全城边界、城区和多中心道路，请使用[大都市视图](METROPOLITAN.md)。两个入口共享全球规划，检查尺度和玩家日志基础键各自独立。

[全球规划](CIVILIZATION.md) 决定区域画像、聚落位置、人口、土地额度和交通走廊。[局部生成](../engine/settlement/stream.cpp) 对选中的测区勘测地形，按顺序构建街网、[功能区和街区](URBAN_MORPHOLOGY.md)、[地块](PARCEL_GENERATION.md)、[建筑](ENVELOPE.md)、[田块](AGRICULTURE.md)与[市政网络](INFRASTRUCTURE.md)。同一配置可用于无窗口检查和 Vulkan 场景。

## 选择输入

| 入口 | 来源与尺度 |
|---|---|
| `--settlement global` | 以 `--seed`、`--region-level` 和 `--population` 建立规划。默认 L4，目标人口 3 亿，默认打开[整球相机](MULTI_REGION.md)。指定 ID 时，无旧图层和修改的独立城市进入都市视图，其他地点加载局部测区。 |
| `--settlement metro`、`metro-名称` | 按聚落 ID 或具名样区生成整座城市、城镇或乡村。按 Page Up 或 Page Down 切换城区。 |
| `--settlement study-名称` | [14 个对照样区](../engine/settlement/scenarios.hpp) 采用种子 74821，各自选定区域、画像和人口预算。桥隧样区读取局部选线，极寒样区保留无聚落地表。 |
| `--settlement plain` 等固定场址 | 不带区域配置，用于局部生成器对照。只有此类入口接受 `--rings`。 |

```bash
build/release/omg_civilization summary
build/release/omg_runtime --settlement global --seed 74821 --region-level 4 --population 300000000
build/release/omg_civilization study gx-mixed build/gx-mixed
build/release/omg_runtime --headless --settlement study-gx-mixed --validation --frames 5 --capture build/gx-mixed.ppm
```

将样区 `study.csv` 中的 `plan`、`region` 和 `layout` 与运行日志核对。图层查看方法见[全球调试视图](INSPECTOR.md)。下列固定场址图片保留为局部生成器第 2 版的历史对照。

![四圈平原聚落的斜俯视图](images/urban/skyline.png)

## 同一场址的城市肌理

固定种子 74821，场址 `plain`，四圈。左图为改动前的 `3f9464d`，右图为生成器第 2 版。两图都是主程序相同正交机位回读。图中上方和左侧可见外围道路两侧的住宅，右下方是密集的老街，点式住宅之间留出庭院。

| 旧版 | 第 2 版 |
|---|---|
| ![原均距街网](images/urban/before.png) | ![新街网](images/urban/overview.png) |

| 观察内容 | 对应实机视图 |
|---|---|
| 街道骨架与地块 | [道路分级](images/urban/roads.png) · [用地分类](images/urban/parcels.png) |
| 房屋、入口与地块所在位置 | [建筑分布](images/urban/distribution.png) · [围合街区和外围街面](images/urban/frontages.png) |
| 转角、过街与街道尺度 | [路口近景](images/urban/junction.png) · [禁建区叠加](images/urban/exclusion.png) · [街道高度](images/urban/street.png) |
| 同种子其他测区 | [海湾](images/urban/bay.png) · [海湾俯视](images/urban/bay-top.png) · [山地](images/urban/mountain.png) · [洪泛区](images/urban/flood.png) · [河谷](images/urban/valley.png) |

规划参考用户提供的两张照片。第一张关注海岸留白、绿丘和分组天际线，第二张关注老街短开间与周边高层的尺度差异。在地资料参见[珠海市政府关于山海空间的报道](https://www.zhuhai.gov.cn/sjb/xw/yw/content/post_3809935.html)、[滨海慢行项目](https://fgj.zhuhai.gov.cn/zwfw/xmspjg/content/post_3808011.html)和[香洲区街区更新资料](https://www.zhxz.gov.cn/xxgk/xzzx/bmdt/content/post_3965870.html)。场址方向只决定从哪里搜索，程序没有读取真实地块、建筑坐标或固定道路图。两张参考照片与旧版实机回读分开使用。

## 运行

```bash
cmake --preset release
cmake --build --preset release
ctest --preset release --output-on-failure
build/release/omg_runtime --settlement plain --seed 74821 --rings 4 --city-view skyline
build/release/omg_runtime --settlement bay --seed 74821 --rings 4 --city-view skyline
build/release/omg_settlement_audit plain
build/release/omg_runtime --settlement plain --move-camera
build/release/omg_runtime --settlement valley --orthographic --layers 249
build/release/omg_runtime --settlement plain --rings 4 --layers 2048
build/release/omg_runtime --headless --settlement hills --validation --frames 5 --capture build/hills.ppm
build/release/omg_settlement_bench coast >build/coast.csv 2>build/coast-sites.csv
```

预设镜头 `--city-view` 可选 `skyline`、`junction` 或 `street`。后两项优先选择近中心的十字路口和建筑较多的主干路人行道。街道相机位于地表上方约 1.85 m。预设不能与 `--orthographic` 或 `--move-camera` 同用。完整复现命令及统计口径见[阶段验收](../.agent-team/reports/phase6.md)。

使用 WASD 平移焦点，左键拖动旋转，上下键俯仰，滚轮缩放。Tab 在普通视图和道路地块组合间切换。数字键 1 到 0、减号和等号可以独立切换，启动时 `--layers` 使用下表数值之和。这里的位值只控制显示，调用生成器时请使用 `Request.layers` 的独立枚举。诊断网格叠加在地表上，按需隐藏建筑和植被。供给量、需求与名义容量在终端逐网输出。

| 键 | 位值 | 内容 |
|---|---:|---|
| 1 | 1 | 聚落规划边界 |
| 2 | 2 | 候选评分，黄色为选中点，红色为拒绝点，缩小可查看外围 |
| 3 | 4 | 中心线 |
| 4 | 8 | 道路等级，主干橙、集散黄、街道蓝、服务紫、步行绿 |
| 5 | 16 | 浅色为实际路口，红色为退界前禁建区 |
| 6 | 32 | 橙色为围合街区，青色为外侧街面 |
| 7 | 64 | 橙红老街、蓝住宅、黄商业、紫塔楼、青滨水、橄榄沿山、绿公园、粉公共设施、褐常规地块 |
| 8 | 128 | 建筑基底和入户通道。商业橙、公共粉，其余按楼层分浅青、蓝和紫（12 层起） |
| 9 | 256 | 地表坡度，10% 及以上为红 |
| 0 | 512 | 洪涝风险，越蓝风险越高 |
| - | 1024 | 四网分色，给水黄、排水蓝、电力紫、通信绿，同时显示灌溉连接 |
| = | 2048 | 管段负载率，青绿至红 |

![建筑基底与路口视距范围](images/urban/exclusion.png)

## 地理与选址

`scenario` 的九个固定方向（plain、hills、coast、bay、mountain、valley、irregular、flood、cold）是种子 74821 的搜索区域中心。更换 `--seed` 会改变地形，可能找不到可建场地。区域内用 5×5 候选点比较适宜性。间距为 88 m 与短轴半长的 0.8 倍中的较大值。小型海岸场址第一轮全部被拒时，以 2.25 倍间距再考察 24 个位置。每个候选点从八个双向走廊各取八个地表样本估算可开发比例、坡度、曲率与可达性。水权重 ≥0.5、洪涝风险 ≥0.8、中心坡度大于 11%、少于 48/64 可用样本、冰或湿地限制、稳定性小于 0.3 会产生拒绝原因。其余点按总分降序，平分按固定行列次序选取。候选 CSV 包含输入方向、偏移、海拔、温度、降雨、各加权项和结果。没有可行点时 `selectSite` 返回完整诊断且 chosen 为空。

`Config.weights` 统一定义地形、地基、水、气候、资源、交通、洪涝、坡度和生态九项权重，末三项扣分。海岸型重视低海拔但低洪灾的地带，农业型强调土壤和可用水，工业型强调运输和稳定性。固定场址按 8 种 `Kind` 取间距、长宽比和规划人口密度。带区域画像时从 `RegionalDesign` 读取这些参数，将主要走廊方向作为勘测偏好。规划边界沿道路主轴预留退让空间。需求区给出加权偏好，最终用途由地形和功能分区共同确定。

- 固定场址以 Phase 5 的 384 个 L3 区域格预演 48 小时。全球入口共享对应 L1 到 L6 规划分辨率的冻结快照。通过 World.local 取得按地点海拔修正的气象，使用区域水量、养分、湿地和植被作为先验。气候与水文尚未覆盖整季。河谷切蚀权重来自 Phase 4 relief 原有的 incision，结合区域流量估计河流接近程度。没有定位真实小河岸线。
- 选中后沿东、北切平面以 2 m 间距映射到球面，直接调用 planet::sample，使用径向海拔、岩土、法线、积雪和水权重。地表的两个三角形与 Grid 查询使用相同对角线和重心插值。外围逐环降低采样率，只供观察。保留高度场自身的精度限制。
- 局部四邻优先洪水算法从测区边界向内建立泄流父节点，再反向累计汇水面积。低海拔、区域湿度、洼地蓄水深度和局部汇水量共同给出风险。切蚀强度乘以汇水面积从 8,000 到 24,000 m² 的线性权重，在河槽及四邻格取最大值作为河道指标。地下水深度由湿度、地表高程和风险估计。风险值与土壤稳定性是游戏模型，不能代表实际勘探或洪水重现期。区域格心高程不会用于道路纵坡、地基放样或重力管线。
- 选址失败与路网不可行分开处理。城镇或城市中心没有可用道路时，在同一测区内选取距离原点最近的可用街区角点作为连通分量起点。候选激活前拒绝空路网或所需街区为空的结果，保留旧活动数据。固定场址仍不重选。全球聚落入口在同一规划格中搜索，检查连通街道、可开发街区和可落位建筑，保留失败原因后重试。选择场址先于单街区过滤和用户修改，拆除建筑不会触发重新选址。独立景观与桥隧窗口无需满足建城条件。

## 人口口径

- `Center::population` 是服务区总量。中心本身和下属聚落分别以 `Place::residents` 表示互不重复的人口，不能把两组数字再相加。
- `Layout::population` 由规划面积和设计密度估算，区域聚落受本地人口约束。带区域配置的完整建筑请求在应用拆除后，以住宅基底面积乘层数、按 72% 可用比例和每人 32 m² 估算容纳人数，每栋至少一人。
- `Snapshot::residents` 受住宅容纳人数和聚落人口双重限制，剩余统计人口记入 `offsite`。单街区数据仅包含所选范围，勿将多个请求的 `offsite` 累加。容量计算不扣除退台或内院，也未分配具体住户。

## 身份、加载和用户修改

**存档兼容性**　局部 `Config.generator` 保持第 2 版。区域配置还将规划身份、环境层级、地区设计、用地、作物与水额写入基础键。区域版本或输入变化可能产生新键。旧版 CITY1 增量档不会自动重放到新版地块。保留旧档，局部生成器第 1 版可用 `3f9464d` 还原旧布局，建立明确的地块对应后通过 `readChanges` 的迁移回调和 `exportChanges` 另存。直接修改版本号会丢失地块语义。行星和环境的生成版本不变。

Config 的世界种子与行星定义、聚落 ID、生成及配置版本、环境版本、候选区方向、类型、规模、权重共同决定基础键。地形和拓扑版本沿用 Definition。浮点按二进制位进入键，确定性限同构建与数学库。稳定对象从父身份、对象类别和局部地址派生。生成时检查跨类别 ID 冲突。耗时与句柄不参与身份。

`Request.layers` 可以组合 Settlement、Districts、Streets、Neighborhoods、Lots、Buildings、Networks。可指定单街区 ID 提取地块或建筑。局部请求先计算选址和必要前置数据，再保留请求层及站点摘要。区域聚落即便只请求摘要也要验证建筑能否落位。全球统计直接读取 `GlobalPlan`，无需逐个调用 `generate`。分区多边形随 `Districts` 或 `Neighborhoods` 输出，田块与灌溉须请求完整测区的 `Lots`。区域容量统一核算，`Networks` 禁止单街区截断。Stream 使用 ResourceManager 的代际句柄，请求替换时取消独占队列任务并释放句柄，运行中的旧工作只能写旧发布槽。缓存保存最近三个成功生成结果，失败不覆盖活动租约。

固定场址的 `--rings 1` 按场址选择小型类型，2 为镇，3 至 4 为城市。中大型运行场景按 108 m 半开正方形划分路段中点、路口和建筑入口。工作线程使用完整邻接求截距，按页输出道路与合批远景楼体。每帧最多发出三项、接收两项。相机与阴影视锥都不可见时释放。近景建筑细节目前在主线程生成。逻辑图、地表和建筑定义仍常驻，不能直接外推到全球。场景切换尚需重建 Pages。树木共享网格并按实例变换提交，未做 GPU 多实例批绘制。完整 Streets 请求支持 probe 垂直探测，路面使用渲染三角形，建筑使用保守高度包络。未驻留完整路面时拒绝探测。没有动态车辆、角色控制或连续行星漫游。

```cpp
using namespace omg::city;
Request r{};
r.config = scenario("plain");
r.edits = readChanges("village.city", r.config.key());
auto before = generate(r);
if (!before.buildings.empty()) {
    auto parcel = before.buildings.front().parcel;
    appendChange("village.city", r.edits, parcel, {false, 0x996644});
    auto after = generate(r);
}
```

`--city-edits village.city` 读取独立增量日志。CITY1 以换行提交、按修订和基础键校验，记录地块的拆除或恢复与外墙线性色。修改应用后重新核算建筑需求。文件锁、旧前缀比对、链式校验、短写循环、文件和目录同步用于保护单档，限制 8 MiB。完整记录损坏时拒绝读取，已有有效记录时可跳过未完成的尾部。迁移回调负责地块重映射，exportChanges 在新路径发布并读回校验，保留源档。没有内置跨生成器地块匹配、自由建造编辑器或真实断电验证。删除状态和重绘可跨重建保留。

![街道高度的沿街商铺](images/urban/street.png)

参阅[性能测量](PERFORMANCE.md)与[验收范围](../.agent-team/reports/phase6.md)。
