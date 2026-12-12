# 大都市规划与实机巡览

从广州河网到香洲海湾，每个样区只生成一份完整的规划。城区、道路和公共空间先在球面上确定。相机移动时，引擎为附近的街区构建网格，始终沿用同一批道路、地块和建筑身份。现实资料校准规模、人口和用地，地形和布局由 OMG 生成。参见[各地数据、年份和口径](METRO_REFERENCES.md)。

![广州级样区的河道与连续城区，Vulkan 俯视回读](images/metro/guangzhou-top.png)

## 从地图进入街道

在仓库根目录[构建 Release](../README.md#cachyos-构建与运行)。首次导出请给出新目录或空目录，已有成果不会被覆盖。

```sh
cmake --preset release -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset release --target omg_runtime omg_metropolitan
build/release/omg_metropolitan guangzhou build/gz
build/release/omg_runtime --settlement metro-guangzhou
build/release/omg_runtime --settlement metro-xiangzhou --city-view bridge
build/release/omg_runtime --settlement metro-guilin --city-view street
```

打开 `build/gz/index.html`，在城区分区、建筑密度、道路层级、人口、就业、公共空间和城乡腹地间切换。选择城区可定位中心，复制对应的启动命令。规划工具无需 GPU，实景由运行时单独渲染。

| 操作 | 行为 |
|---|---|
| 0、1 | 0 回全域，1 俯瞰当前选择。启动时加 `--orthographic` 可用正交投影 |
| 2、3、4、5 | 天际线、路口、街面、桥梁。命令行用 `--city-view skyline`、`junction`、`street`、`bridge`。桥梁视角需要可用的过河段 |
| Page Up、Page Down | 按导出的城区顺序切换，可在飞行中改向 |
| 左右方向键 | 改选中心并退出城区锁定 |
| WASD、鼠标左键拖动、滚轮、上下方向键 | 平移、水平旋转、平滑缩放、调俯仰。街景相机有离地高度保护，仍是检查相机 |
| Esc | 退出 |

```sh
district=$(awk -F, 'NR==2 {print $1}' build/gz/districts.csv)
build/release/omg_runtime --settlement metro-guangzhou --district "$district" --city-view street
python3 tools/metro_catalog.py --planner build/release/omg_metropolitan \
  --runtime build/release/omg_runtime --size 1280x720 --validation --output build/metro-atlas
```

[图集工具](../tools/metro_catalog.py)逐个核实规划 ID、版本摘要、建筑数和相机类型。生成的 `build/metro-atlas/index.html` 可离线打开，支持两个地区并排核对与跳转单城图层。只查看部分地区可在命令末尾加 `--studies guangzhou xiangzhou shenzhen`。省去 `--runtime`、`--size`、`--validation` 时只导出数据与地图。没有截图的记录不显示实景。

![香洲式样区的桥梁、海湾和城区，Vulkan 运行时回读](images/metro/xiangzhou-bridge.png)

## 入口和可调规模

- `--settlement global` 默认打开[整球](MULTI_REGION.md)。`--planet --center ID` 从行星相机进入对应聚落。大中小城市在近地加载都市规划，城镇、村庄、农场与独立耕地保留原落地链路。
- `--settlement global --center ID` 独立查看聚落。无图层、无旧修改且为主城市时自动进入都市视图。传统检查器仍可用 `--layers` 或原有 `--city-edits`。保留 `study-*`、工程剖面和局部市政测试。
- `--settlement metro --center ID` 对任意已分配的聚落使用统一层级，包含村庄和农庄。省略 ID 选人口最多的独立主中心。`--settlement metro-名称` 采用具名样区的固定输入。将 ID 按无符号 64 位整数或字符串处理，避免 JavaScript 和表格软件舍入。
- [无窗口工具](../tools/metropolitan.cpp)的 `global` 与运行时的 `metro` 接受同样的种子、区域层级、总人口、中心和面积选项。只有运行时接受 `--city-plan` 重放全球配方。固定样区的中心 ID 属于该样区的世界，不能直接用在默认世界中。

```sh
build/release/omg_metropolitan global --seed 74821 --census > build/places.csv
build/release/omg_metropolitan global --region-level 2 --population 750000 --target 20 build/town
build/release/omg_runtime --settlement metro --region-level 2 --population 750000 --target 20
```

`--target` 指建成区，`--development` 指开发上限，`--jurisdiction` 指辖区，单位均为 km²。没有指定的量由模型求解。必须按这三个量从小到大排列，且具备足够用地、市场需求和可达土地。`--extra-centers` 增加次中心需求，上限 32。面积档位为村落 0.04–4、小镇 5–30、小型城市 30–50、中型城市 50–200、大型城市 200–600、超大都市 600–1,500。全球规划的人口等级与这些面积档位分别判断。自动模式受真实用地额度约束，可低于档位下限。

## 小组团的成因和新规划过程

原[全球规划](GLOBAL_SETTLEMENT.md)已分配区域人口、行业、土地和交通走廊。原来的局部生成器每次只调查聚落锚点附近最多四圈街廓。该视图用来检查道路、剖面和建筑，既没有主城与腹地共有的边界，也没有把全城需求落实到所有街坊的容量。扩大镜头或并列加载五个区域都不会在这些局部图之间补齐街道。

种子 74821 的聚落 `14891676709917541022` 仍归属区域 1108。对照命令为 `build/release/omg_runtime --headless --planet --center 14891676709917541022 --size 960x640 --frames 16 --capture build/world.ppm`。下表给出同一入口的首个就绪帧。实际落点和取景跟随各自的规划，不能据像素直接比较面积。

| 基准 `0eb21be` 的局部测区 | 当前整座城市的近地视图 |
|---|---|
| ![旧局部场址](images/metro/world-before.png) | ![统一都市规划](images/metro/world-after.png) |
| 发布 127 条路段、154 栋建筑 | 全城 242,965 段道路、418,690 栋规划建筑。此帧细化 238 页，包含 17,736 个建筑代理 |

1. **统一身份。** [都市规划](../engine/settlement/metro/plan.cpp)在行星、陆块、区域和 `Place` 之下建立 `Plan`，包含中心、城区、街坊、街廓与地块。世界分配的居民和岗位只计一次。相邻聚落的独立地盘作为禁建范围，城内的卫星城和村镇分摊本都市的总账。
2. **勘测与选址。** [弯曲图幅](../engine/settlement/metro/survey.cpp)使用共享角点和地心射线。站点记录水陆、高程、坡度、土壤、植被、冰盖与河道。海面不消耗陆域预算。用陆地相邻边和通过坡度、净空检查的候选桥连通两岸。核心优先选在可承载需求的连片台地，避免被锚点附近的孤丘困住。缺地时只允许扩展自动求解的搜索范围，指定的辖区始终保留。
3. **城市生长。** [扩展](../engine/settlement/metro/growth.cpp)沿可达土地累积地形、滨水和区域交通成本。先长出连续主城区，再为适宜的次中心、卫星城、产业园和农业市场留地。开发边界含后续可利用的土地，未建部分允许保留林地和农业。
4. **分区与骨架。** [城区分配](../engine/settlement/metro/districts.cpp)沿可通行网络竞争服务范围。CBD、旧城、三档住宅、商业、工业、物流、教育、医疗、行政、交通、滨水及生态等功能影响岗位、建筑类型、开放空间和服务设施。[道路](../engine/settlement/metro/network.cpp)从都会与城市快速路逐级连接主次干道、集散路、支路和住宅街，匝道与地面交叉口分别建模。保留货运、公交、轨道预留段及区域高速桥隧。预留段不代表已运行的列车。
5. **地块和容量。** [用途](../engine/settlement/metro/land_use.cpp)根据服务半径、人口和岸线布置中央、区级、社区、邻里及滨水公园、绿廊、广场和运动场。[楼面核算](../engine/settlement/metro/detail.cpp)按退距、多边形边界、坡度、临水限高和高宽比裁剪轮廓，逐层扣除退台和中庭。住宅按净面积 32 m²/人换算。商业、工业、公共服务、交通和农业岗位分别核算。缺住房时，先调整可建的层数，只能在岗位有余量时转换普通商业地块。必要时在城市住宅地块内增加进深并提高公寓比例。每一步按实际可生成的建筑重新计量。低密山镇可缩紧外围再做容量试算。
6. **腹地。** [农地](../engine/settlement/metro/farming.cpp)依据耕地、园地、林地额度以及气候和水土条件分配。行列、作物、净种植面积、需水量与市场归属共用同一份记录。农路沿可行地面汇入服务点。农宅、棚屋、田埂与果树由实际地块和出入口定位。保留自然植被，不能种植的冰地、湿地和坡地不强行补足目标。

![广州级中心区街道与建筑外壳，Vulkan 街景回读](images/metro/guangzhou-street.png)

## 怎样避免过界突变

**在同一座城市内。** 区域画像在街坊中心取样。可达性和交通由道路两侧共同决定。[过渡求解](../engine/settlement/metro/transition.cpp)沿相邻的可通行街坊交换八轮用途权重，叠加地势、气候与次中心就业影响。主导用途仍可查询。住宅、办公、外墙遮阳与高度参数平滑变化。河道、保护地和物流用地排他限制仍有效。第一次拟合楼层后还会比较隔街实际楼面，修正细长地块和限高留下的落差。沿岸按实测干地、气候和道路净空种植，向周边建筑和农田边缘逐渐减量。

**在不同距离之间。** [空间索引](../engine/settlement/metro/stream.cpp)按相机到弯曲街坊四边形的最近距离选页。共 288 个目标页，其中最多 12 个建筑页。过渡期间两份页会短暂共存，页数限制不等于显存字节上限。

| 表示 | 默认进入距离 | 保留信息 |
|---|---:|---|
| 都市 | 常驻底图 | 每排建筑的覆盖、均高、峰值、退距和材质，突出塔楼保留实测退台，另有交通与农地轮廓 |
| 城区 | 4,600 m | 按地块重建建筑代理，保留公园步道、运动场和树位 |
| 街坊 | 1,550 m | 街面、出入口、街树、林分、滨水带与果园 |
| 建筑 | 230 m | 以 64 m 量化焦点细化，195 m 内生成完整外壳与入口，远侧继续用代理 |

拉远时三个距离分别放宽 8.5%、13% 和 18%。新页就绪前保留旧页，随后在 0.46 秒内用互补覆盖切换，阴影同步。单步最多推进 0.05 秒，半途折返保留当前权重。重点高楼的楼顶位置、街道边界和公园树位跨层复用。首次生成和大批量上传仍可能出现长帧，见[性能记录](PERFORMANCE.md)。

**在整球与城市之间。** [行星接入](../game/runtime/metro_world.cpp)提前加载目的地，每帧最多预热 12 片，以 4 MiB 为软预算，允许一片单独超出。14–70 km 高度区间渐变，在城市图幅外缘混合行星地表。城区切换从当前相机姿态起飞，旋转和对数距离连续变化。街道相机从主城飞向卫星城时经过实际城郊与开敞地。

## 量法与样区复核

[连续性分析](../engine/settlement/metro/analysis.cpp)独立检查道路图和连续街廓。图幅角点归一化为地心方向，以球面超额乘行星半径平方求 m²。行政范围包括内陆阻隔，开发边界按勘测格选取，建成区累加实际使用的街廓与规划公共空间。整格或整街坊纳入使面积略有取整差异。道路跨越的外部农田、桥下水面和孤立保护地不增加建成面积。

连续街廓只沿同一段地面街道两侧的真实临街边合并。另报纯陆地最大分量和加上有效桥梁后的主城。通往独立卫星城的长道路可连接交通图，但不能填平两地之间的空隙。建筑占地、总楼面、密度场和人口城镇化率分别记录。显式指定开发上限时，若最后一个完整街坊会突破上限，规划器拒绝该配置并报告原因。

| 样区 | 建成区 km² | 连续主城 km² | 公共空间 km² | 建筑数 | 分配人口 | 分配岗位 |
|---|---:|---:|---:|---:|---:|---:|
| 广州 `guangzhou` | 1,431.99 | 1,404.36 | 175.71 | 394,158 | 19,101,000 | 8,102,023 |
| 深圳 `shenzhen` | 987.49 | 962.27 | 116.58 | 258,001 | 18,248,500 | 8,107,581 |
| 珠海 `zhuhai` | 237.24 | 227.24 | 43.70 | 54,242 | 2,543,100 | 1,072,735 |
| 香洲 `xiangzhou` | 128.36 | 122.75 | 18.18 | 28,844 | 1,443,500 | 594,449 |
| 金湾 `jinwan` | 34.82 | 34.72 | 4.69 | 10,144 | 468,000 | 177,719 |
| 斗门 `doumen` | 51.05 | 48.12 | 9.81 | 12,117 | 631,600 | 269,299 |
| 桂林 `guilin` | 129.02 | 122.31 | 17.22 | 31,153 | 1,444,600 | 432,573 |
| 柳州 `liuzhou` | 262.01 | 248.80 | 25.10 | 62,569 | 2,355,500 | 927,948 |
| 南宁 `nanning` | 465.08 | 437.91 | 53.88 | 125,474 | 6,808,900 | 2,372,547 |
| 沿江 `river` | 1,189.68 | 1,159.50 | 118.32 | 326,682 | 11,999,218 | 5,598,946 |
| 沿海 `coast` | 881.00 | 853.62 | 130.79 | 223,730 | 7,327,235 | 2,702,944 |
| 山地 `mountain` | 339.77 | 324.59 | 45.93 | 90,386 | 3,972,973 | 1,275,686 |
| 卫星城 `satellites` | 1,218.57 | 1,189.00 | 122.97 | 356,785 | 14,606,061 | 5,111,567 |
| 农业腹地 `farms` | 524.91 | 502.70 | 61.64 | 139,905 | 5,217,751 | 2,026,891 |

以上为各自独立的模拟结果。珠海全市与下辖各区不叠加。香洲的 539.76 km² 为土地面积参考，128.36 km² 由模型生成。岗位是容量规划的分配结果，未模拟逐人通勤。

广州级样区的辖区、开发范围和建成区实算为 7,434.41、2,134.88、1,431.99 km²。纯陆地最大连续片区 813.01 km²。保留河流，用 19 处桥梁连接两岸后，连续主城占建成区约 98.07%。共有 82 个功能城区、12 个标记为次中心的节点、55,796 个街廓和 193,023 段道路。路网覆盖 1,180 个 L12 行星瓦片，跨瓦片路段 13,271 条。住房可容纳 24,028,056 人，岗位容量 9,378,195 个。主城核心和外围平均规划强度分别为 0.822、0.202。1,185 对跨城区相邻街坊的平均楼高绝对差均值 2.31 m，P95 为 6.61 m。

### 导出数据和复测

- `summary.json` 含输入来源、规划身份、面积、中心与街段计数、用地、容量、分行业分配、连通性、跨界差值、外部路线、阶段计时和进程峰值内存。`floor_fit` 记录住宅与就业校准倍率以及住宅地块的紧凑程度。
- `boundaries.csv` 存辖区、开发范围及城区边段，`districts.csv` 和 `centers.csv` 按 ID 关联。`core_lots.csv` 提供核心区地块样本。坐标使用局部东、北方向的米。经纬度属于生成行星。
- `access.csv` 记录对外路线，`farm_routes.csv` 记录农田到市场的下一跳、所用街段与距离。没有外部可达目标时不伪造路线。
- `global --census` 在同一个全球分配结果上逐个规划、核验再释放聚落。CSV 的 `status` 区分通过、容量不足、断连和生成失败。不要把一个聚落的建筑 LOD 预算乘以全世界聚落数当成运行内存。

```sh
cmake --build --preset release
ctest --preset release --no-tests=error -R '^(Metro[^.]*|metropolitan|PlanetFlight)[.]|^runtime[.]metropolitan$' --output-on-failure
build/release/omg_runtime --headless --settlement metro-guangzhou --size 1280x720 \
  --route metro-descent --frames 420 --capture-sequence build/descent --profile build/descent.csv --validation
```

`--route metro` 从空中穿越共享街道的相邻城区，`metro-descent` 从全貌降至街面，`metro-fringe` 从有路可达的田地经市场进入城区。序列独占一个新目录，日志、存档和性能文件放在目录外。单张 `--capture` 取首个就绪帧。通过 [Vulkan 测试](../tests/metro_graphics.py)可复核路线、几何、修改与连续帧。

录制降落时每个采样步最多发起 18 个细页请求，等这一批完成后按 30 Hz 推进渐变。极短序列若只够取起终点，最后一帧会先完成余下的细化，日志以 `Metro endpoint extra_steps` 报告额外步数。完整降落建议至少 181 帧。等待时间计入 `update_ms`，逐帧 PPM 回读也会增加耗时。交互模式始终异步加载。独立测性能时去掉回读和验证，仅保留 `--profile`。

## 独立重建与玩家修改

[都市 ID](../engine/settlement/metro/plan.hpp)由聚落、画像及生成器版本派生。街坊使用相对锚点的有符号地址。街廓、临街面和槽位提供建筑设计种子。[地块 ID](../engine/settlement/metro/detail.cpp)还包含四个角点的行星坐标，按毫米取整。城区可按其街坊集合独立调用 `generate`。扩边或增设次中心会重新求解全城的网络与容量。仅改变页号、栅格偏移时，原地块上的修改继续生效。街坊尺度、道路红线或分割方式改变地块边界时，旧修改不会应用到新地块上。

```sh
parcel=$(awk -F, 'NR==2 {print $1}' build/gz/core_lots.csv)
build/release/omg_metropolitan guangzhou --city-edits build/gz.city --parcel "$parcel" --paint B56042
build/release/omg_metropolitan guangzhou --city-edits build/gz.city
build/release/omg_runtime --settlement metro-guangzhou --city-edits build/gz.city --city-view street
```

用 `--demolish` 代替上色可记录拆除。日志使用独立的普通文件，勿与[全球配方](REPLAY.md)混用。读入或追加前校验整份日志。原地块消失、重复或使用无法解析的试验版编号时，报告冲突并保留文件。远景也解析被改动的街廓，避免拆除的建筑再次出现。导出统计描述基础规划。当前不自动计算拆除后的搬迁、企业变动与税收。

地块键的高 8 位来自街廓 ID，余下 56 位由槽位种子及四角勘测值散列得到。加载时先用 256 位集合筛选街廓，只有前缀匹配才细分地块并核对完整键。多个街廓可以共享前缀。即使已找到全部目标，仍检查其余候选是否存在重复。修改遍布所有前缀时，工作量接近全量扫描。

庭院的树位和铺装从地块键派生。角点散列域、量化精度和前缀位数参与规划修订号，都市 ID 保持稳定。即使建筑数与面积相同，不同修订的流送页也不能互用。重新生成图集时需同时更新实景和日志。
