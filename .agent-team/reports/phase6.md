# Phase 6 城市肌理与路口复验

2026-12-12，`chappie220/my-game`，本地分支 `codex/phase6-procedural-settlement`。对照基线为 `3f9464d`，本轮代码为 `c43f74068fe4adb963d0fded30cec4f5f4cf34c6e594b97ac34915efb64925cb`。图像、文档和任务记录另存。没有推送或合并。

## 建筑为什么围着路口

老版道路大多按 61 m 节距贯通，常规扰动约为节距的 ±4.2%。`polygonize` 的半边追踪只返回道路闭合面，外围道路朝外的一侧缺少用地。`subdivide` 优先分配长街面，每端固定留 5 m，转角按路口圆再退 0.3 m。随后在窄条地块前部放入大矩形。旧版确实已有临街入口和铺装避让，但未保留完整过街及视距范围，也没有为宽地块优先尝试深入院落的方案。

修订保留原有选址、寻路、半边、地块裁剪、建筑、管网和流送。现在由分区和地形决定路网切分和尺度。新增道路外侧可达条带、分组庭院、过街及视距凸包、失败重选、不同屋顶与退台。参见[道路](../../docs/ROAD_NETWORK.md)、[地块](../../docs/PARCEL_GENERATION.md)及[落位规则](../../docs/BUILDING_SYSTEM.md)。

| 旧版 3f9464d | 新版 c43f740 |
|---|---|
| ![同区旧俯视](../../docs/images/urban/before.png) | ![同区新俯视](../../docs/images/urban/overview.png) |

## 同区检查

种子 74821，`plain`，Urban 四圈。两版中心方向同为 `(0.9143346178092, 0.01999999996245, -0.4044653343331)`。所有计数取自完整逻辑图。禁建区复查使用同一套新版几何规则，不能据此断言旧版建筑直接压在车道上。

| 项目 | 旧版 | 新版 |
|---|---:|---:|
| 围合街区，另列外侧街面 | 80 + 0 | 46 + 13 |
| 围合面积 P10 / P50 / P90，m² | 3,200 / 3,417 / 3,646 | 2,665 / 3,620 / 9,191 |
| 面积 P90 / P10 | 1.14 | 3.45 |
| 高速 / 主干 / 集散 / 街道 / 服务 / 步道，按图边计 | 10 / 10 / 28 / 126 / 3 / 1 | 0 / 9 / 46 / 32 / 28 / 1 |
| T 形 / 普通十字路口 | 31 / 62 | 32 / 26 |
| 地块 / 建筑 / 12 层及以上 | 409 / 404 / 0 | 224 / 177 / 17 |
| 建筑中心距十字路口或环岛中心不超过 25 m | 216（53.5%） | 8（4.5%） |
| 接入口在所属路段里程 30%–70% 之间 | 186（46.0%） | 166（93.8%） |
| 楼心距最近道路红线至少 16 m | 0 | 36，其中围合街区内 19 |
| 道路外侧新增街面上的建筑 | 0 | 19 |
| 基底与禁建区相交或接触 | 257 | 0 |
| 计入各自用地退界后不足 | 282 | 0 |
| 最小净距 / 扣退界后最小余量，m | 0 / −3.5 | 3.133 / 0.300 |
| 成功建筑中采用非首选位置或方案 | 0 | 63 |
| 用途、层数、米取整面宽与进深的不同组合 | 168 / 404 | 153 / 177 |
| 明确禁建的绿地 | 0 | 13 块，8,520 m² |

25 m 与 16 m 是本次分布诊断距离，独立于路口安全几何。红线距离对所有折线段取点到线段距离减去半路宽的最小值。外侧建筑与离道路较远的建筑可以重合。禁建检查使用整个凸基底，双向分离轴检查相交，分离后计算边与顶点间最小距离。街区面积按升序取 `ceil(p × n)` 对应的样本。绿地只合计 `Form::Park` 地块，不含空置地、私家庭院、道路及规划服务半径。

## 同一相机组的实机回读

| 街道 | 用地 |
|---|---|
| ![分级路网](../../docs/images/urban/roads.png) | ![地块](../../docs/images/urban/parcels.png) |
| ![建筑分布](../../docs/images/urban/distribution.png) | ![青色外侧街面与橙色闭合街区](../../docs/images/urban/frontages.png) |
| ![十字路口](../../docs/images/urban/junction.png) | ![禁建区和入口](../../docs/images/urban/exclusion.png) |
| ![街道高度](../../docs/images/urban/street.png) | ![远景](../../docs/images/urban/skyline.png) |

图中红色为退界前禁建区，浅色短线连接楼门与真实临街面。画面右下部的短巷和老街较密，左侧点式楼间距较大，外围街道的外侧也能看到住宅。色表与原始照片参考说明见[聚落文档](../../docs/SETTLEMENT.md)。

| 用地形态 | 建筑数 | 地块面积 m² | 基底覆盖率 | 基底面积 × 层数 / 地块面积 |
|---|---:|---:|---:|---:|
| 老街 | 34 | 10,702 | 38.5% | 1.67 |
| 成熟住宅及外侧住宅 | 52 | 30,569 | 26.2% | 1.28 |
| 商业街 | 54 | 21,072 | 45.3% | 1.77 |
| 塔楼组团，含配楼 | 30 | 35,071 | 20.1% | 2.94 |
| 公共建筑 | 7 | 5,073 | 30.2% | 1.02 |
| 公共绿地 | 0 | 8,520 | 0 | 0 |

分母包括对应类别内留空的地块。最后一列用于比较强度，未减退台。建筑总数下降，商业街仍形成半连续界面，高层组团用更低的基底覆盖供给更多楼面。部分地块间仍较空旷。

## 重复感与异地回归

以每栋基底的中心找最近另一栋，互为最近邻会分别计数。先只比较面宽与进深，各差不超过 2 m，再叠加同层要求。颜色、用途和屋顶设备不参与。楼层调整只在同街区内生效，由已落位的近邻及稳定顺序确定。

| 场址 | 仅宽深相似，旧 → 新 | 再要求同层，旧 → 新 | 新版楼栋 / 高层 | 新版保留绿地 m² |
|---|---:|---:|---:|---:|
| plain | 40.1% → 18.6% | 92/404 → 5/177 | 177 / 17 | 8,520 |
| [bay](../../docs/images/urban/bay.png) | 41.7% → 16.5% | 90/309 → 0/127 | 127 / 7 | 12,701 |
| [mountain](../../docs/images/urban/mountain.png) | 32.5% → 15.3% | 48/286 → 4/124 | 124 / 8 | 32,207 |
| [flood](../../docs/images/urban/flood.png) | 36.8% → 32.1% | 78/291 → 3/53 | 53 / 0 | 46,304 |
| coast | 38.5% → 19.7% | 108/421 → 2/157 | 157 / 22 | 10,775 |
| hills | 34.2% → 9.9% | 74/371 → 2/152 | 152 / 13 | 26,781 |
| cold | 33.7% → 10.9% | 91/415 → 2/192 | 192 / 20 | 8,003 |
| [valley](../../docs/images/urban/valley.png) | 旧版无连通图 | 新版 0/31 | 31 / 1 | 825 |
| [irregular](../../docs/images/urban/irregular.png) | 旧版无连通图 | 新版 3/119 | 119 / 15 | 12,524 |

九个场址合计 1,132 栋，全部通过禁建区及退界检查。七个中心坐标完全一致的可比区域，忽略层数时相似比例从 920/2,497 降至 157/982，即 36.8% → 16.0%。再要求同层时为 581/2,497 → 18/982。洪泛区平面轮廓仍较重复，进一步收紧到 1 m 时从 44/291（15.1%）升至 9/53（17.0%）。这些比例不能衡量全部视觉相似性。

## 实现、独立测试与审查

- studio-cto 负责数据契约、地形、集成、开放街面、深院落位、实机检查与审计。道路工作树候选 `a0b3fae`，建筑候选 `02a4345` 与 `0ca4f85`，按文件核对接收。工作树与候选引用保留，未合并分支。
- independent-code-reviewer 在 `7d95367` 发现独立分割路径缺失禁建区、步道可分配车位两项阻塞。`8e69cc8` 补齐测试并复审通过。后续修订了滨水型、近邻楼高、公园入口与基准统计，`c43f740` 复审通过。
- test-engineer 独立执行 Debug 91/91，63.49 s，含 5 项 GPU 测试、行星和环境。7 项无效命令行组合均被拒绝。96 组带边界的合成测区生成 19,109 个地块、15,276 栋。995,082 组禁建及入口检查、9,256 条步行或车行路径、7,737 处车位检查无失败。完整铺装、仅中心线和缺少部分路口信息时分割结果一致。1,176 条外侧街面中的 2,032 栋分块重建一致。另测 96 组未提供外边界的场景。证据位于本地 `build/morph/qa/` 的 `signoff-c43f740.txt`、`outer-c43f740.log` 和 `compare-c43f740.log`。
- 开发中扩展至洪泛区后，固定尺寸水岸住宅有 21/53 栋近邻相似。第一次调整仍有 13/53，低于 16% 的回归要求未通过。引入低层窄宅、短翼和相邻屋顶高度协调后为 3/53。中间构建的失败保留在本地日志，验收仅采用冻结代码的复测。
- 集成环境为 CachyOS、Clang 23.1.5、Ninja、C++23。Release 87/87，4.22 s。聚落 CPU ASan+UBSan 37/37，87.60 s。TSan 37/37，86.25 s。Sanitizer 未覆盖桌面驱动。未改 Phase 4、5 生成代码及 Vulkan 后端。实机为 Wayland、GTX 1050 Ti、Vulkan 1.4.312，请求 1.3。16 组 960 × 640 主程序回读均完成 5 帧，开启核心及同步验证，未发现验证错误。逐图检查了主视角、图层、[小聚落](../../docs/images/urban/village.png)与异地结果。
- 新旧版本在相同条件下测量，见[性能记录](../../docs/PERFORMANCE.md)。已检查构建警告，`git diff --check` 及 Studio 校验通过，Studio 自动化测试 10/10。

## 复现

从仓库根目录运行，输出留在 build。旧版回读与新版本分别运行相同的平原正交命令。以下脚本使用 Bash。

```bash
cmake --preset release
cmake --build --preset release -j4
ctest --preset release -j3 --output-on-failure
cmake --preset debug -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset debug -j4
ctest --preset debug -j3 --output-on-failure
for preset in asan tsan; do
  cmake --preset "$preset"
  cmake --build --preset "$preset" --target omg_settlement_tests -j4
  ctest --preset "$preset" -j3 -R 'City|Settlement' --output-on-failure
done
for site in plain bay mountain flood coast hills cold valley irregular; do
  build/release/omg_settlement_audit "$site"
done
mkdir -p build/urban
urban_capture() {
  local output=$1
  shift
  SDL_VIDEO_DRIVER=wayland build/release/omg_runtime --settlement plain --rings 4 \
    --seed 74821 --validation --frames 5 --capture "build/urban/$output.ppm" "$@"
}
urban_capture overview --orthographic
urban_capture roads --orthographic --layers 8
urban_capture parcels --orthographic --layers 64
urban_capture distribution --orthographic --layers 128
urban_capture frontages --orthographic --layers 160
urban_capture junction --city-view junction
urban_capture exclusion --city-view junction --layers 144
urban_capture street --city-view street
urban_capture skyline --city-view skyline
```

旧版没有禁建区字段。下列审计在独立临时目录展开旧源码，保留原选址、道路、地块、建筑和生成器版本，仅借用新增字段与路口几何代码，关闭网格输出。旧版地块仍只读取原半径。旧版图像和七区近邻统计另外使用未改动的旧程序和库。

```bash
ref=$(mktemp -d build/urban-v1.XXXXXX)
git archive 3f9464d engine | tar -x -C "$ref"
cp engine/settlement/{model.hpp,roads.hpp,pavement.cpp} "$ref/engine/settlement/"
clang++ -std=c++23 -I"$ref" -O3 -ffp-contract=off "$ref"/engine/settlement/*.cpp \
  tools/settlement_audit.cpp -Lbuild/release -lomg_environment_core -lomg_planet \
  -lomg_foundation -lglm -o "$ref/audit"
"$ref/audit" plain
```

## 范围与下一步

住宅组团和老街仍为程序化原型，地面基底为矩形，窗框和树形仍有复用。[海湾俯视](../../docs/images/urban/bay-top.png)可见岸线采样锯齿，洪泛区有大块低植被覆盖的空地。尚未实现逐时日照或通风求解、消防车辆扫掠、实际车流或整座城市的连续加载。

平原一小时供水、排水、电力、通信的已服务量 / 需求分别为 24.33 / 111.54、168.11 / 171.36、2,800 / 5,069.76、12,800 / 23,015。沿用已有容量模型，存在明显缺口。详见[市政模型和单位](../../docs/INFRASTRUCTURE.md)。新版会拒绝直接重用旧版地块增量，需明确迁移。下一阶段 [Building Interiors](../../docs/ROADMAP.md) 先从真实入口、楼层轮廓和室内连通开始。

---

## 历史记录 · Phase 6 首次垂直切片

以下为修订前留存的原始验收记录，图表和测试数量对应旧候选。

2026-12-12。目标仓库 `chappie220/my-game`，分支 `codex/phase6-procedural-settlement`。基线为本地与远端核对一致的 `565e398d5d010577fe35042bb8984a102c12e23999848799ca24f4b7d52912fc`。验收代码候选为 `26d2c49aef175fe052cdbc7dd6905e87e04451ba582a62feb7a6fa55c8daeed1`。文档与任务账本单独提交，未推送或合并。

## 交付与归属

- studio-cto 负责共享数据接口、选址、地表、总体布局、增量记录、流送、渲染、集成及缺陷修复。Phase 4 地貌向外公开已有切蚀值。Phase 5 环境只提供区域先验。局部路面和建筑使用重新采样的地表。
- 道路与路口在 codex/p6-roads 的 510ae22，街区地块与建筑在 codex/p6-lots 的 a337feb，市政与地下在 codex/p6-utilities 的 a77937d。三处工作树均以 095731b 的接口起步。独立先行编译后按文件核对接收，集成分支另修净空、形态和分页。
- performance-engineer 在相同设备测量初版，集成负责人以相同脚本重测。代码审查与验收由没有参与实现的两个角色完成。见[启动与接口](../../docs/SETTLEMENT.md)、[性能口径](../../docs/PERFORMANCE.md)。

## 门禁

| 检查 | 实际结果与本地证据 |
|---|---|
| 编译 | CachyOS，Clang C++23，CMake + Ninja，Debug 图形开关 ON 及 Release 成功。ASan、TSan 单独构建聚落测试目标。未更改 GLSL、SPIR-V ABI 或 Vulkan 后端。 |
| 独立测试 | test-engineer 对最终候选执行 Debug 全量 76/76，57.03 s，含 5 个 GPU 标签用例。日志 build/p6/qa/test-26d2c49.log。额外三线程探针在平原、丘陵和洪水区分别请求全量、地块与网络，再倒序请求街区建筑。11 个街区 98 栋、2275 条连接与独立道路 ID 一致。分页与整图的 97626 个三角形逐顶点比对相同，移出视锥再加载仍一致。见 build/p6/qa 的 probe-26d2c49、pages 和 cli-26d2c49.log。 |
| 集成回归 | Release 72/72，含全年环境测试，3.43 s。聚落 CPU ASan+UBSan 22/22、TSan 22/22。日志 build/p6/lasttest.log、asan3.log、tsan3.log。未在 Sanitizer 下重验桌面进程或执行真实断电。 |
| 静态与运行时 | git diff --check 通过。GTX 1050 Ti Vulkan 1.4.312 上请求 1.3，960×640 Wayland，核心与同步验证未报错。主程序回读村庄、近景、地块、管网、城镇和四圈场景，见 build/p6/accepted。目视可见门窗、屋顶、路缘、过街线和环岛。当前楼体重复度高，近景前景可能遮挡部分街面，远景材质和植被简化明显。 |
| 接口 | 原有行星、环境和参考场景回归通过。9 个 CLI 错误场景拒绝非法层级、模式冲突和与修改档同址、硬链接、符号链接的输出。迁移新档可继续追加，原档保持不变。 |
| 独立审查 | independent-code-reviewer 对 ea26caa 初审未通过。修正行星 ID 和种子混合冲突、迁移导出、独立层道路引用、环岛净空、空图替换和大聚落分页，补反例后复审 26d2c49 通过。 |
| 性能 | 三档各 15 个 CPU 样本及 237 个稳态 GPU 对齐样本。冷建、上传和稳态分开计，详见性能文档。 |

## 固定世界

种子 74821，搜索区及评分数据可通过 `build/release/omg_settlement_bench 名称` 重建，标准错误输出候选 CSV。洪水区 25 个候选中，10 个因淹没风险、4 个因可建面积不足被拒，另 10 个评分较低。测试按种子重跑，校验图连通、纵坡、水体、路口与街区、地块可达、退界、楼体分离、管线半径、排水方向、需求与身份。独立六类路口夹具覆盖生成图中少见的多臂汇交。

| 场址 | 入选海拔 m | 道路边 | 街区 | 地块 | 建筑 |
|---|---:|---:|---:|---:|---:|
| plain 平原 | 265.15 | 12 | 4 | 23 | 23 |
| valley 河谷 | 502.43 | 11 | 3 | 43 | 43 |
| coast 海岸 | 12.03 | 22 | 8 | 37 | 36 |
| hills 丘陵 | 1223.18 | 12 | 4 | 30 | 30 |
| mountain 山地 | 2755.43 | 11 | 3 | 26 | 24 |
| irregular 不规则地形 | 1761.24 | 12 | 4 | 40 | 36 |
| flood 低洼地 | 3.92 | 11 | 3 | 45 | 45 |
| cold 高纬 | 531.32 | 12 | 4 | 28 | 26 |

平原村庄在设计小时内满足供水 4.766 m³/h、排水 22.941 m³/h、用电 216.635 kW、通信 1045.19 Mb/s。四圈聚落分别满足 64.94/82.92、310.27/323.06、2800/3880.5、12800/17680.3。排水包括暂存，容量缺口实际保留。当前设施源点为外部接入，未推演资源补给。

## 已修复与开放问题

首次集成临时快照曾缺少市政实现末尾，引用成员排序与垂直探针重载解析失败，接收完整实现并修正类型后复测。短引道高曲率导致接头翻转，缩短搜索门数并预留接头。调整农业连片和海岸弯曲后，CityRoads.ShortApproachesReserveMiter 暴露极端障碍使中心断连。保留禁建与纵坡约束，允许退回原方向走廊一次，Release、ASan 和 TSan 重跑通过。

本次验收限可运行垂直切片。后续工作由任务账本跟踪。主要边界为逻辑图常驻、近景网格主线程生成、完整路面才能使用碰撞查询、无跨聚落道路及车道转向、无时间推进管网和自动改线、无自由自建或动态室内通行。没有验收最终写实质量或大规模开放世界。

Studio 账本和技能目录在补齐聚落文档后复验通过。执行 `python3 tools/validate_studio.py --codex --codex-roles` 识别 21 项技能、22 个角色与 15 张任务卡。客户端另报两个插件图标路径警告。执行 `python3 -B -m unittest discover -s tests -p test_studio.py` 通过 10/10。
