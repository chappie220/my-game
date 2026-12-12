# 都市圈诊断与验收

## 选对输入

读取 [Study](../../../../engine/settlement/metro/plan.hpp)、[Options](../../../../engine/settlement/metro/options.hpp)、[统计口径与来源](../../../../docs/METRO_REFERENCES.md) 和 [CLI](../../../../tools/metropolitan.cpp)。固定样区使用自己的种子、人口与区域配置，自选参数走 global。模型按地点和区域画像生成，现实地名只用于说明样区参数。核对真实数据时查原始公报、规划或统计年鉴，记录发布者、链接、基准日期、单位、包含的行政单元和人口范围。无法核实的数值保留为未知。不要用现实路网底图替代生成。

- 分别核对行政范围 jurisdiction、开发边界 development、建成目标 target，单位 km²。C++ Options 以零值选择模型推算。global 命令行省略对应选项即可推算，显式面积必须为正。广州有三种口径。香洲全区和本部范围不同，全区土地不能直接填作建成区。跨省样本还需区分市区、城区和建成区。
- 拿 [球面勘测](../../../../engine/settlement/metro/survey.cpp) 和 [面积及连通分析](../../../../engine/settlement/metro/analysis.cpp) 独立复算。地块轮廓使用实际球面点，核算街道分摊、公共空间和空洞。检查 m² 与 km² 换算。禁止把整个分区面积、预算、像素或建筑投影相加当作建成区。
- 对照 [规划顺序](../../../../engine/settlement/metro/plan.cpp)。先核实地形、候选地及 [增长路径](../../../../engine/settlement/metro/growth.cpp)，再查 [城区分配](../../../../engine/settlement/metro/districts.cpp)、[风貌和强度](../../../../engine/settlement/metro/transition.cpp)、[街网](../../../../engine/settlement/metro/network.cpp)、[用地](../../../../engine/settlement/metro/land_use.cpp) 与 [地块容量](../../../../engine/settlement/metro/detail.cpp)。修改上游后复算下游，明确缺地、容量不足或无法连通的处理。

## 判断过渡断在哪里

1. 固定世界和镜头，分别看地形屏障、共享街边、跨桥连通和全部道路连通分量。比较最大陆上连片、桥接主城与卫星聚落，统计跨 Tile 端口和不可达路径。验证次中心经骨干路连回主城，不能把任意远程公路当成连续街区。
2. 在共享边两侧按距离取样，把城区边界与同区街边分别统计。记录密度差的分布与最差位置，再看容积率、楼高、地块尺度和风貌。仅标签改变时允许相邻区域渐变。山崖、水岸、保护地、专用工业用地需保留物理约束。
3. 若数据平滑而画面跳变，对照 [空间索引和切换](../../../../engine/settlement/metro/stream.hpp) 与 [运行时发布](../../../../game/runtime/metro_display.cpp)。沿同一路线前进、反向、停在边界、强制迟到。检查缩略层、代理和完整建筑的坐标、色彩、拆除标记与阴影。区分移动引起的画面变化和单帧缺失。
4. 固定 Plan 的身份与修订号再请求街区。扩区、增加次中心或变更地块划分时，明确哪些 ID 应保持、哪些缓存应失效，用按毫米取整的行星坐标检查四个角点，逐条确认修改能在原址命中或报告冲突。单页生成只能证明该页命中。

## 查真实输出

- 对照 [实地块的容量计算](../../../../engine/settlement/metro/detail.cpp) 与 [楼层退台](../../../../engine/settlement/building_profile.hpp)。核心、次中心和货运区的近邻转变要抽样实际建筑，不要用规划密度代替。将同样的街坊在远景街面、代理、近景间折返。比较峰值屋顶在球面的角点、起伏、窗台与反光，复核编辑区不会在卸载后复活。
- [农田](../../../../engine/settlement/metro/farming.cpp)区分用地、实际种植面积、保有量和年播种量。追踪 farmParent 到实际村口或集散点，用 farm_routes.csv 复核各段街路、长度与汇流，作物分项见 summary.json。调查认定的林地面积与[连续树冠](../../../../engine/settlement/metro/woodland.cpp)分开检查。海面、低温、坡度与桥下净空用实际地表采样验证。
- 从 districts.csv 取 district_id 选区，用 `--settlement metro-地区键 --district ID` 和 PageUp、PageDown 折返。在城市间切换用整球入口。固定样区是独立规划，不能把对照图集中的切图当成连续飞行。
- [全局逐点导出](../../../../tools/metropolitan.cpp)选 `global --census`，逐行查 status、分配缺额、跨块边、道路分量和田块可达性。只验证默认选中的最大城市会遗漏缺地村庄。不要把独立选址的辖区直接加总成行星面积。

## 可复测入口

在仓库根目录使用新的导出目录。规划测试不依赖 GPU。所有图形测试默认用 `--headless` 直接回读 Vulkan 离屏图像。避免在用户桌面创建窗口，批量录制可用 `--fps 30` 限速。

    cmake --preset release
    cmake --build --preset release --target omg_metropolitan omg_settlement_tests omg_runtime
    ctest --preset release --no-tests=error -R '^(Metro[^.]*|metropolitan)[.]'
    out=$(mktemp -d build/release/city-check.XXXXXX)
    ./build/release/omg_metropolitan guangzhou "$out/guangzhou"
    ./build/release/omg_metropolitan xiangzhou "$out/xiangzhou"
    ./build/release/omg_runtime --headless --settlement metro-xiangzhou --city-view street --frames 8 --capture "$out/street.ppm"
    ./build/release/omg_runtime --headless --settlement metro-guangzhou --route metro-descent --frames 270 --profile "$out/descent.csv" --capture-sequence "$out/descent"
    ./build/release/omg_runtime --headless --settlement metro-xiangzhou --route metro --frames 180 --capture-sequence "$out/crossing"
    ./build/release/omg_runtime --headless --settlement metro-guangzhou --route metro-fringe --frames 300 --capture-sequence "$out/fringe"
    python3 tools/metro_catalog.py --planner build/release/omg_metropolitan --output "$out/catalog" --studies guangzhou xiangzhou shenzhen guilin --runtime build/release/omg_runtime --validation

[图集](../../../../tools/metro_catalog.py)默认读取 planner 的全部样区。用 `-DOMG_GRAPHICS_TESTS=ON` 配置后再单独执行 `ctest --preset release --no-tests=error -R '^runtime[.]metropolitan$'`。用 [GPU 测试](../../../../tests/metro_graphics.py)检查回读、序列、编辑恢复和运行时与规划器的一致性。对照 summary.json、CSV、交互图层与实机回读。64 位 ID 在前端保留字符串。规划、地块明细、实际几何和 GPU 上传分别计量。输出地图的测试约束见 [导出回归](../../../../tests/metropolitan.py)，流送行为见 [卸载与恢复](../../../../tests/metro_stream.cpp)。

## 复核受限场址与离线切换

先看[生成说明](../../../../docs/METROPOLITAN.md)和 [MetroPlanning](../../../../tests/metro_planning.cpp)。位置偏移异常时按 `global --seed N --census` 查 `core_offset_m`、原目标、紧凑后目标和实际辖区。用同一 `--seed` 与 `--center` 导出单城，复查可达台地、桥梁坡度、保护地以及 `floor_fit.infill`。从生成的楼层轮廓扣除退台与内院再换算住房，保留服务设施和岗位，不得把分配数直接写成容量。地形反例优先覆盖种子 42、2024、2026 和 99278，后者的默认全球人口分配与同种子的香洲样区不同。

用 `OMG_METRO_BROWSER=/path/to/chrome ctest --preset release --no-tests=error -R '^metropolitan[.]'` 复查地图和图集。查看窄屏的七图层、两地并排、缺图回退、快速改向和减少动态效果设置。公园跨层检查要对照实际提交的中景步道顶点以及近景树位。地图切换、实机相机飞行和网格交接各有时钟，分别验收。
