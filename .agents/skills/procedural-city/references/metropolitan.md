# 都市圈诊断与验收

## 选对输入

读取 [Study 与 Options](../../../../engine/settlement/metro/plan.hpp) 和 [CLI](../../../../tools/metropolitan.cpp)。固定样区使用自己的种子、人口与区域配置，自选参数走 global。模型按地点和区域画像生成，现实地名只用于说明样区参数。核对真实数据时查原始公报、规划或统计年鉴，记录发布者、链接、基准日期、单位、包含的行政单元和人口范围。无法核实的数值保留为未知。不要用现实路网底图替代生成。

- 分别核对行政范围 jurisdiction、开发边界 development、建成目标 target，单位 km²。C++ Options 以零值选择模型推算。global 命令行省略对应选项即可推算，显式面积必须为正。广州有三种口径。香洲全区和本部范围不同，全区土地不能直接填作建成区。跨省样本还需区分市区、城区和建成区。
- 拿 [球面勘测](../../../../engine/settlement/metro/survey.cpp) 和 [面积及连通分析](../../../../engine/settlement/metro/analysis.cpp) 独立复算。地块轮廓使用实际球面点，核算街道分摊、公共空间和空洞。检查 m² 与 km² 换算。禁止把整个分区面积、预算、像素或建筑投影相加当作建成区。
- 对照 [规划顺序](../../../../engine/settlement/metro/plan.cpp)。先核实地形、候选地及 [增长路径](../../../../engine/settlement/metro/growth.cpp)，再查 [城区分配](../../../../engine/settlement/metro/districts.cpp)、[风貌和强度](../../../../engine/settlement/metro/transition.cpp)、[街网](../../../../engine/settlement/metro/network.cpp)、[用地](../../../../engine/settlement/metro/land_use.cpp) 与 [地块容量](../../../../engine/settlement/metro/detail.cpp)。修改上游后复算下游，明确缺地、容量不足或无法连通的处理。

## 判断过渡断在哪里

1. 固定世界和镜头，分别看地形屏障、共享街边、跨桥连通和全部道路连通分量。比较最大陆上连片、桥接主城与卫星聚落，统计跨 Tile 端口和不可达路径。验证次中心经骨干路连回主城，不能把任意远程公路当成连续街区。
2. 在共享边两侧按距离取样，把城区边界与同区街边分别统计。记录密度差的分布与最差位置，再看容积率、楼高、地块尺度和风貌。仅标签改变时允许相邻区域渐变。山崖、水岸、保护地、专用工业用地需保留物理约束。
3. 若数据平滑而画面跳变，对照 [空间索引和切换](../../../../engine/settlement/metro/stream.hpp) 与 [运行时发布](../../../../game/runtime/metro_display.cpp)。沿同一路线前进、反向、停在边界、强制迟到。检查缩略层、代理和完整建筑的坐标、色彩、拆除标记与阴影。区分移动引起的画面变化和单帧缺失。
4. 固定 Plan 的身份与修订号再请求街区。扩区、增加次中心或变更地块划分时，明确哪些 ID 应保持、哪些缓存应失效，逐条确认修改能命中或报告冲突。单页生成只能证明该页命中。

## 可复测入口

在仓库根目录使用新的导出目录。允许从运行时无窗口的机器先跑数据测试，图形命令需要可呈现设备与窗口服务。

    cmake --preset release
    cmake --build --preset release --target omg_metropolitan omg_settlement_tests omg_runtime
    ctest --preset release --no-tests=error -R '^(Metro[^.]*|metropolitan)[.]'
    out=$(mktemp -d build/release/city-check.XXXXXX)
    ./build/release/omg_metropolitan guangzhou "$out/guangzhou"
    ./build/release/omg_metropolitan xiangzhou "$out/xiangzhou"
    ./build/release/omg_runtime --settlement metro-xiangzhou --city-view street --frames 8 --capture "$out/street.ppm"

对照 summary.json、CSV、交互图层与实机回读。64 位 ID 在前端保留字符串。规划、地块明细、实际几何和 GPU 上传分别计量。输出地图的测试约束见 [导出回归](../../../../tests/metropolitan.py)，流送行为见 [卸载与恢复](../../../../tests/metro_stream.cpp)。
