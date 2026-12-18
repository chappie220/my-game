# 写实工业文明、地下世界、公共交通与职业系统进度

**M8 进度（2026-12-19，北京时间）**　113 种原型中已有 105 种进入运行时外观生成。三城联动 16 个行业，计件职业增至 15 个。全库 459/462 通过，3 项历史失败，跳过 0 项。图形 26/26、ASan 与 UBSan 选测 36/36 通过。CachyOS 与 GTX 1050 Ti 4GB 真机性能未验证。第 16 节记录核算口径、操作路径、实机画面和待验事项。

**M7 历史进度**　港城 HBA 与海外山城 ALP 双向客运、W1 湾区渡轮、C1 海运和飞行员计件已经接入工业测区。选测 36/36 通过，8 张实机截图经过逐张复核。第 15 节记录操作、测量值、适用范围和限制。用户已验收。

**M6 历史进度**　工业城和港城已通车。G101 和 K201 可以跨城乘坐，F2 运钢，H6 接驳港城滨水区。高铁司机完成一次合格交班的基价为 1200.00 元。选测 32/32 通过，详见第 14 节，用户已验收。

**M5 历史进度**　用户已验收工业测区、公交地铁换乘、F1 货运与预留高铁站。M5 当时选测 28/28 通过，详见第 13 节。

**M4 历史进度**　工业测区已接入燃气联合循环电站、光伏、区域物料调度和两种技术工单。选定 CTest 24/24 通过，八帧独立复评均分 7.875/10。第 12 节记录操作、约束、测试范围和画面证据。

**M3 历史进度（2026-12-18，北京时间）**　M3 已接入工业测区。住宅乘 B1 到厂后可沿西侧通道进入三类自然洞穴、铁矿和科研楼。回放开采 1 吨铁矿，交车 120.00 元，实验报告返工后 800.00 元，最终两笔回执共 920.00 元。全量轮 439/442 通过，三项失败与 M0–M2 相同。M3 逻辑检查点为 `78c2076`。第 11 节记录其后重建的十个画面、两次验证范围及性能开销。

第 1–3 节保留 M0 提交的原始审计和行号，第 4–6 节记录设计约定、阶段目标和最初蓝图。第 7 节保留初版 M1 的记录。第 8 节更新涉及画面、车体及选址的内容。第 9 节记录 M2，第 10 节记录 M3 逻辑与首版画面。第 11 节重建已由用户验收。第 12 节 M4 已由用户验收。M5–M8 尚未验收。

**M0 历史结论**　现有测区能给厂房分配水、电、排水并判定设计小时能否投运。厂房室内被显式排除，投运记录没有驱动工件、派工或发薪。都市街道上的公交与轨道标志用于规划。首条可玩路线应从同一份实测聚落快照打通住宅、道路、站台、车厢与车间，再用一次可恢复的验收交易证明库存和工资一致。

## 1　仓库与复现边界

| 项目 | M0 记录 |
|---|---|
| 根目录、分支 | /root/code/my-game，默认分支按本地 refs/remotes/origin/HEAD 为 origin/main，当前 main 跟踪 origin/main |
| HEAD | 6ec8fde9fae0a7d5cf608ebf41e3cacbda4e573e5552fde589125ff6b524b23b，与本地 origin/main 一致，提交时间 2026-12-18 08:10:02 +0800 |
| 起始状态 | `git status --short --branch` 仅有 `## main...origin/main`。不更新远端引用，不切分支。构建取 Git 对象，排除本地 build 和工作树增量 |
| 文件边界 | .gitignore:1 忽略 /build/。仅本页纳入版本管理范围，临时脚本和证据在 build/colab-cache/。遵守 AGENTS.md §1–22、GEMINI.md 和本轮 M0 写入范围 |
| 目录 | engine/ 含基础设施、RHI、环境、星球、聚落、住宅、物理、流送、持久化。game/ 含 runtime、settlement、gameplay、hillside、highrise、shop、xiangzhou、vehicles、character、quests。另有 shaders/、tools/、tests/、assets/、docs/ |
| 资产 | HEAD 下 assets/ 共 46 个跟踪文件。terrain、nature 有 FP16 权重与金样，hillside 有两阶段和 lower 权重，highrise/commercial 有商业模型、金样和训练 CSV，character 有 human.glb，audio/weather 有 WAV 和清单。未见公交、六轴机器人或工件专用资产 |

### 构建、生成器与测试入口

- CMakeLists.txt:1–32、53–71、124–135 和 game/settlement/walkable_targets.cmake:43–54 定义 CMake ≥3.25、C++23、SDL3 ≥3.2、GLM、Vulkan ≥1.3、glslc、spirv-val/dis、Python、ZLIB、json-c、PNG、GTest，字体依赖按发现启用。着色器由 tools/shader_build.py 编译校验。CMakePresets.json:3–58 提供 Ninja 的 debug、dev、release、asan、tsan，默认 clang++，远端覆盖为 g++-14。
- engine/foundation.cmake 与 CMakeLists.txt:71–157 串起 foundation、planet、environment_core、settlement、home、nature、platform、RHI 和 omg_runtime。独立工具有 omg_environment、omg_civilization（全球、样区、地图、检查）、omg_metropolitan、omg_settlement_audit 和 core/memory/environment/settlement 基准。omg_terrain_train、omg_nature_train 排除在默认构建之外。
- CMakeLists.txt:164–264 同时使用 GTest 发现与显式 CTest，包括 metropolitan、civilization、settlement、home、天气、大气、environment.year（Release）、diffusion、planet、graph、texture、mesh、platform、runtime.*。engine/foundation.cmake 另注册 foundation。game/{hillside,highrise,shop}/targets.cmake 与 game/settlement/walkable_targets.cmake:5–118 注册住宅、综合楼、商铺、布局、步行、香洲、角色、车辆、统一行星及存档测试。OMG_GRAPHICS_TESTS 默认关闭，开启后包含串行离屏 Vulkan 与虚拟 SDL 用例。下文统计 CTest 条目，单个条目可能包含多项断言或一整组 GoogleTest。

### omg_runtime 参数索引

以 game/runtime/main.cpp:603–609 的 parse → runRuntime 及 game/runtime/runtime.cpp:74–98 的场景分派为准。下表列出各组开关，组合受 CLI 互斥规则约束。

| 用途 | 开关与边界 | game/runtime/main.cpp |
|---|---|---|
| 参考场景和诊断 | 默认材质场景，--triangle、--objects、--lights、--material-test、--visibility-test、--stress-resources、--far-origin、--move-camera、--orthographic、--no-shadows、--window-check | 118–319 |
| 离屏复现 | --headless（--hidden 同义）、--validation、--size、--frames、--fps、--capture、--capture-sequence、--capture-audio、--profile、--graph。序列目录须全新，输出路径须互异 | 235–319、544–550、578–598 |
| 行星、环境与天气 | --planet、--site、--seed、--route、--terrain-only、--world-layer、--tile-debug、--tile-log、--planet-stats、--environment、--environment-log、--weather、--weather-speed、--weather-transition、--weather-audio-demo、--hour、--time-scale、--paused | 118–319、388–424、571–577 |
| 聚落与都市 | --settlement plain、study-KEY、global、metro、metro-KEY、walkable，配合 --city-view、--layers、--rings、--center、--region-level、--population、--city-plan、--city-edits、--district、--target、--development、--jurisdiction、--extra-centers。无局部限定的 global 转整球，metro 有 metro、metro-descent、metro-fringe 镜头路线 | 118–218、500–570 |
| 可玩入口 | 单独 --play 默认 plain 步行。--building、--cutaway、--no-hud、--walkable-view、--walkable-audit、--character-creator、--character-asset、--xiangzhou-view、--ai-effort 分别依模式使用。study-xiangzhou --play 默认街区，指定旧导览或地址走测区住宅。--planet --play 进入统一街区 | 40–66、425–485 |
| 独立建筑 | --hillside-house、--style、--house-view、--house-weights，--highrise、--mode apartment/office、--floors、--commercial-weights、--highrise-view，--shop、--type cafe/store、--shop-view、--frontage-side，--mixed-use、--mixed-view、--mixed-guest | 40–117、320–387 |
| 持久化 | --home-state 局部档，--world-state 探测检查点，--world-save 统一行星档。后者要求 --planet，排斥 --center、旧档及一般基准路线。--planet 与 --settlement 当前互斥 | 406–424、500–511、558–598 |

交叉阅读 README.md 与 docs/ 下的 ARCHITECTURE.md、METROPOLITAN.md、MULTI_REGION.md、WORLD_GENERATION.md、GLOBAL_SETTLEMENT.md、REGIONAL_STREAM.md、ROAD_NETWORK.md、INDUSTRY.md、BUILDING_SYSTEM.md、INTERIORS.md、XIANGZHOU_PLAYABLE.md、RENDERING.md、PERFORMANCE.md。层级与边界重点参照 ARCHITECTURE.md:54–93、MULTI_REGION.md:70–78、INTERIORS.md:138–143。以下按实际调用点区分规划、生成、可视化和玩法。

## 2　Colab 基线

| 项目 | 实测或范围 |
|---|---|
| 本地 | 1.9 GiB 主机，仅检索、打包、整理证据和写文档。未本地构建或运行套件 |
| 远端 | omg-build，CPU High-RAM（标称 8 vCPU / 50 GiB），Ubuntu 24.04.5 LTS x86_64，KVM AMD EPYC 7B12，4 核 × 2 线程，nproc=8。free -b 报 54,750,392,320 B，Swap 0 |
| 工具链 | CMake 3.31.10、Ninja 1.11.1、GNU 14.2.0、SDL3 3.2.8 缓存、Vulkan 开发包及 Khronos 验证层 1.3.275 |
| 图形设备 | PHYSICAL_DEVICE_TYPE_CPU，Mesa 25.2.8 llvmpipe（LLVM 20.1.2，256 bits），设备 API 1.4.318，应用请求 Vulkan 1.3。vulkaninfo 无 DISPLAY 且报告 XDG_RUNTIME_DIR 未设，测试使用离屏路径 |
| 参考目标 | **未验证**。CachyOS、GTX 1050 Ti 4 GB 须另测。PERFORMANCE.md:330–337、616–622 的旧路线、帧数、分辨率和设备均不同。软件光栅时间与主机内存不能折算为目标帧率或显存 |
| 构建 | Release 配置成功，Ninja 375/375，链接 omg_runtime。GCC 共 23 条 -Warray-bounds 诊断，均涉及 game/shop/store.cpp:118–134 的 Rack[3] 排序。count 源码取 2 或 3，仅凭编译警告不能断定越界，尚未用 ASan 复核 |
| 全套 CTest | **423 项，420 通过、3 失败、0 跳过、0 禁用**。耗时 1368.42 s，CTest 非零退出。gpu 标签 18/18 通过（1015.33 s），其余 402/405 通过。完整套件仅跑一次，重跑三项另列 |
| Vulkan 验证 | runtime.log 与 LastTest.log 中未检出 [Vulkan validation]、VUID-、Validation Error 或 Validation Warning。该结论限于所收集的日志，并非所有子进程原始输出 |
| 回收 | 2026-12-18 北京时间约 09:26–09:56 一次按需会话，失败返回仍触发 EXIT。启动前和终止后执行 `/root/.local/bin/colab sessions`，均返回 `[colab] No active sessions found on server.` |
| 离屏冒烟 | 1280×720，晴天、当地 12 时、low，Rendered=5，26 条 loading、5 条 run，进程墙钟 30.715 s。启动摊销 mean_wall_ms 5946.381，末次 last_gpu_ms 575.853 |
| 帧时间 | run 的 frame_ms 依次 10330.7、122.977、2738.74、818.214、583.766。均值 2918.879 ms，中位 818.214 ms。对应 gpu_ms 读回 29.1444、9525.28、1245.48、594.845、575.853，首值可能来自加载帧 |
| 内存与流送 | 峰值 RSS 2,189,552 KiB（2.088 GiB）。末行 mesh_bytes 176,226,908、cache_bytes 12,650,496，visible 72、resident 384、generated 384、cancelled 6、evicted 0、latency_ms 10193.2。该延迟为整组激活统计 |
| 验证与画面 | runtime.log 确认核心和同步验证已请求，engine/rhi/vulkan/context.cpp:144–175 在缺层时显式失败。实看 PPM 转出的 m0.png，有路面、斑马线、沿街商店、车辆及咖啡任务 HUD，近处树干遮挡部分中央视野。运行时日志显示实测建筑保留 194、替换 3、道路 149。这张图只证明现有街区呈现 |

在根目录执行 `bash build/colab-cache/run_m0_burst.sh`。脚本用 git archive 导出该 HEAD 的 engine、game、tests、shaders、tools、assets 和两个 CMake 根文件。压缩包 SHA-256 为 `e547dae707e37f85e41ad1e46786c1bde0efbc20fe7a3f71ebb3ca5aaf7b1d32`，远端 sha256sum -c 通过。先准备输入，再注册 `trap '/root/.local/bin/colab stop -s omg-build || true' EXIT`，随后调用 restore_omg_colab.sh。以下均在 /content/my-game 全新目录执行，省略日志重定向。

```bash
export SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy
cmake --preset release -DCMAKE_CXX_COMPILER=g++-14 -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset release -j 8 -- -k 0
ctest --preset release -N
build/release/omg_runtime --headless --validation --planet --play --frames 5 \
  --size 1280x720 --ai-effort low --weather clear --hour 12 \
  --capture evidence/m0.ppm --planet-stats evidence/m0.csv
ctest --preset release --no-tests=error -j 8 --output-on-failure \
  --output-junit /content/my-game/evidence/ctest.xml
```

统计口径见 game/runtime/runtime.cpp:133–143、221–229 和 game/runtime/planet_session.cpp:143–148、625–649。只对 run 统计更新到提交的墙钟时间，单列 loading。mean_wall_ms 将启动等待等摊入完成帧。gpu_ms 为设备时间戳读回，有一帧延迟。独立 Python 进程以 subprocess.run 执行一次运行时，取 time.monotonic 差和 resource.getrusage(RUSAGE_CHILDREN).ru_maxrss（KiB）。mesh_bytes、cache_bytes 与 RSS 覆盖范围不同，不相加。5 帧为冒烟测量，不能代表稳态。

本机证据位于忽略目录 `build/colab-cache/`。本次控制台日志为 `m0-1797557207.log`，`m0.GKbdAg/evidence/` 下保留 ctest.xml、list.log、LastTest.log、runtime.log、validation.log、m0.csv、m0.png、四组样区 CSV、两份重跑日志与六个逐址日志。m0.png 的 SHA-256 为 `1dac6d7803e8f6ebc4c7ebd43e2d497ecd90e89cffcdb850682a16120b279fef`。未提交缓存或二进制产物。

### 回归诊断

- #30 `CityMorphology.FrontagesKeepFullConflictAndSightEnvelopeClear` 在 tests/city_morphology.cpp:137、164 失败。按用途、楼层、取整宽深去重得到 166 种 / 222 栋，74.77%，断言要求严格超过 75%（664 > 666 不成立）。失败点是形态多样性，不能推断交叉口发生重叠。
- #205 `HomeSession.StreetAndExposedSoilBothReachTheHillsideDoor` 和 #206 `HomeSession.CrossTheOpenDoorAndWalkAroundTheShelfToAWindow` 在 tests/interior.cpp:146–157、183–205 构造固定地址会话时抛出 `no walkable address for the selected building or settlement`。game/gameplay/neighborhood.cpp:76–119 同时筛 ID、平面、地块、站立面，现有异常不足以定位具体筛除原因。后续应记录生成器实际输出和被排除的条件，不放宽断言或改用任意地址。
- 以下在同一远端按顺序另跑，两轮均复现上述三项失败，复跑不计入总数。工作目录为 /content/my-game/build/release，SDL 环境同上。

```bash
./omg_settlement_tests --gtest_filter=CityMorphology.FrontagesKeepFullConflictAndSightEnvelopeClear --gtest_repeat=2
./omg_home_tests --gtest_filter=HomeSession.StreetAndExposedSoilBothReachTheHillsideDoor:HomeSession.CrossTheOpenDoorAndWalkAroundTheShelfToAWindow --gtest_repeat=2
```

再从 /content/my-game 逐址运行 `LP_NUM_THREADS=2 build/release/omg_runtime --headless --size 320x240 --frames 1 --play --settlement AREA --rings N --seed 74821 --building ID`。这只检查地址启动，不执行整段窗边导览。三个退出码为 1 的日志均报同一个地址异常。runtime.interiors 通过，不能据此消除固定地址失败。

| AREA | N | ID | 退出码 |
|---|---:|---|---:|
| mountain | 2 | 15366772716325544494、15242912516225076159 | 均为 1 |
| bay | 1 | 10363604781334834977 | 0 |
| irregular | 1 | 12611820492644126841 | 0 |
| coast | 1 | 2333323372171896682 | 0 |
| flood | 4 | 15607605526740795978 | 1 |

### 同次构建的工业样区抽查

全套中的 Industry.* 四项及 Studies.FactoryCommissioningOnRealServices（tests/studies.cpp:86–100）均通过。在同一会话内用 colab exec 单独调用已链接的导出器。复现时在空输出目录执行下列命令。按 tools/study.cpp:13–45、83–109 的 study.csv、buildings.csv、plants.csv 核算，每厂只计首个阻碍。这里的“可投运”仅表示设计检查通过。

```bash
for key in manufacturing xiangzhou delta gx-mixed; do
  build/release/omg_civilization study "$key" "evidence/$key"
done
```

| 样区 | 区域格号 | 建筑 | 厂房 | 可投运 | 首个阻碍 |
|---|---:|---:|---:|---:|---|
| manufacturing | 1181 | 30 | 7 | 6 | 缺水 1 |
| xiangzhou | 1515 | 47 | 7 | 5 | 排水不足 2 |
| delta | 76 | 73 | 17 | 17 | 无 |
| gx-mixed | 377 | 216 | 23 | 4 | 缺水 13、缺电 6 |
| 合计 | 4 个样区 | 366 | 54 | 32 | 22 厂受限 |

manufacturing 的 plan 为 7837052202823909504，layout 为 6840592562488491575。样例 Plant 5237272760823298748 对应建筑 1242365455371540937、货运边 8633158053559280323，供水 0.547415 m³/h、供电 39.1011 kW、预处理量 0.465303 m³/h、最小间距 108.791 m。这些 ID 仅作回归对照。车身转弯、住宅到站及车间净空仍须实测，不能硬编码此厂为任务目标。

## 3　能力审计矩阵

**已可游玩** 指有控制输入、运行时反馈和能复核的玩法链路。**已有部分实现** 指已有算法、组件或局部闭环。**仅有规划数据** 指选址、预算、可达性或设计量。**仅有视觉代理** 指只有呈现。**尚未实现** 指沿相关数据结构、生产者、消费点和测试检索未发现该功能。**未验证** 指证据不足。每行只评价所列能力。以下 `S/` 代表 `engine/settlement/`，`R/` 代表 `game/runtime/`，行号固定到本页 HEAD。

矩阵共 42 项，其中已可游玩 7 项、已有部分实现 15 项、仅有规划数据 10 项、仅有视觉代理 3 项、尚未实现 6 项、未验证 1 项。此处按审计问题统计，第 5 节另按路线涉及的种类统计。

### 3.1　工业、市政与就业

| 能力 | 状态 | 源码证据与边界 |
|---|---|---|
| 固定测区与区域落地 | 已有部分实现 | S/scenarios.hpp:20–39、S/scenarios.cpp:5–19 提供 14 个样区，含 manufacturing、xiangzhou、pass、crossing。R/settlement_view.cpp:185–194 解析 study- 前缀。S/site.cpp:121–149 另有 bay、plain、valley、coast、hills、mountain、irregular、flood、cold。irregular 的 Industrial 类型不保证区域投运 |
| 工业园和物流组团 | 仅有规划数据 | S/metro/growth.cpp:364–372、S/metro/districts.cpp:114–142、S/metro/land_use.cpp:29–32、174–191、S/metro/transition.cpp:133–166 按规模生成工业与物流节点、用途和过渡权重 |
| 局部工业分区 | 仅有规划数据 | S/zoning.hpp:6–24、S/zoning.cpp:104、198–274 按需求、临街、连片与冲突安排工业地和绿带。S/stream.cpp:75–86 仅区域配置走 zoneBlocks，随后分地建房 |
| 工业隔离 | 仅有规划数据 | S/zoning.cpp:8–14、S/zoning.hpp:19、S/industry.cpp:67–93 按边界最小间距检查。居住等 25 m、商业 12 m、保护地 45 m、水域 60 m，重工 ×2、下风 ×1.4。无暴露或污染扩散模拟 |
| Factory 建筑生成 | 已有部分实现 | S/model.hpp:148–162、S/buildings.cpp:25–32、158、401–402、1156–1185 将工业地映射为厂房，标准原型单层双坡，生成外壳、入口与钢结构语义。S/metro/detail.cpp:113–114、408–414 另有都市地块模型 |
| 货运道路条件 | 仅有规划数据 | S/lots.cpp:443、S/industry.cpp:14–41、179–182 要求临接宽至少 8 m 的集散路或主干路且连通主干。双向拓扑未核验货车转弯与交付 |
| 装卸场地 | 仅有规划数据 | S/buildings.cpp:305–334、522–528、S/industry.cpp:55–65、183–184 检查前场 ≥3.75 m、矩形 ≥7×3 m、在地块内且离开基底，记录 loading。未做装车、排队、收货 |
| 都市场坪显示 | 仅有视觉代理 | R/metro_geometry.cpp:156–171 绘制到门铺面及 serviceBay。该四边形不能证明车辆已经靠泊 |
| 水、电、排水、数据网络 | 已有部分实现 | S/utilities.hpp:7–39、S/utilities.cpp:113–136、224–276、390–406 有管线、终端、流量与容量分配。厂房水电负荷依楼面面积，排水含供水的 85% 及雨水。R/settlement_view.cpp:486–495 可画负载，未接逐步生产消耗 |
| Plant、commission | 已有部分实现 | S/industry.hpp:6–24、S/industry.cpp:95–141、143–196、S/stream.hpp:11–23、46、S/stream.cpp:159–165，Networks 层且 zones 非空才按厂生成、排序。按地、隔离、货运、场地、计量和预处理给出首因。tests/industry.cpp:54、87、106、127 覆盖稳定性和拒绝条件 |
| 预处理、排放 | 仅有规划数据 | S/industry.cpp:111–123、186–193 优先留出雨水排量，取剩余排水和 5% 电力可处理量的较小值。capacity 单位 m³/h，截留和残余为 kg/h，不能当件/小时 |
| 就业容量 | 仅有规划数据 | S/global.hpp:29–39、S/population.cpp:20、S/metro/detail.cpp:315–345、603–616、652–659 按可用面积分部门和配额，普通厂房每 58 m² 估一岗，农储每 180 m² 计运输岗。无员工身份与劳动合同 |
| 办公工位、价签 | 仅有视觉代理 | engine/highrise/commercial.hpp:13、game/highrise/clusters.cpp:155、R/shop_store_models.cpp:254–256 的工位组合与货架标价不执行工单或交易 |
| 自动化车间、六轴机器人、夹具、工件、原料与成品库存 | 尚未实现 | S/interior.cpp:182–200 直接排除 Factory 且普通层高上限 5.5 m。game/gameplay/neighborhood.cpp:122–140 对未拟合建筑保留阻挡体。S/interior.hpp:21–36、S/furnishing.cpp:390 未提供车间语义 |
| 领工、验收、返工、计件工资、账本、故障恢复 | 尚未实现 | game/quests/quest_manager.hpp:10–51 仅三条目标链，engine/persistence/world_save.hpp:18–45 无工单与余额。S/stream.cpp:163 和 tools/study.cpp:105–109 生成、导出投运记录，未发现推进订单的运行时消费者 |

### 3.2　道路、交通、地下与空间

| 能力 | 状态 | 源码证据与边界 |
|---|---|---|
| 测区路网与寻路 | 已有部分实现 | S/roads.hpp:5–11、S/roads.cpp:38–64、363、596–653 从地面代价生成图，双向按时间寻路，步行排除 Highway、车辆排除 Path。结果索引依赖当前图，无车道级时刻表 |
| 区域交通走廊 | 仅有规划数据 | S/global.hpp:45–57、S/corridors.cpp:42、170、212、270–273、314–315 保存端点、等级、代价、桥隧数，工业用地影响走廊成本。未提供城际班次 |
| 跨区接入与路径 | 已有部分实现 | S/access.hpp:54–68、S/access.cpp:284、353、456 可挂接局部道路和都市网络，按 ID 查询。拓扑连通不能证明整条路已铺装可驾驶 |
| 都市公交、轨道预留、货运标志 | 仅有规划数据 | S/metro/plan.hpp:286–292、S/metro/network.cpp:123–134、198–199、278–317 在 Street 记录 transit、railReserve、freight，以公交和轨道计数得到可达分。S/metro/land_use.cpp:240–241 用于退让。S/metro/transition.cpp:161–166 传播影响。metro 指大都市 |
| 实体公交、列车、上下客、站台调度、随车局部坐标 | 尚未实现 | game/vehicles/vehicles.hpp:9–18 只有 electric、trail。R/walkable_view.cpp:638–655 进入驾驶位，engine/persistence/world_save.hpp:18–26 只有两辆车和驾驶索引。没有线路、班次和乘客实体 |
| 货车配送和装卸操作 | 尚未实现 | S/industry.hpp:11–19 只有货运边与装卸多边形，game/vehicles/vehicles.hpp:9–18 无货车或载荷。货运中断不能从静态 freight 字段直接推算 |
| 公路桥隧选线 | 已有部分实现 | S/highway.hpp:6–32、S/highway.cpp:73–96、149–172、206–228、291–303 求纵断面、桥跨或隧道覆土，标记风机、排水和出口站位，可沿线采样。未做风机运行 |
| 桥隧巡览外观 | 仅有视觉代理 | R/crossing.cpp:52–66、81–106 画洞身并改局部地表网格。不能据此认定地层已挖空或洞内有接触、逃生玩法 |
| 地下设施占位 | 仅有规划数据 | S/utilities.hpp:51–65、S/utilities.cpp:103–111、345–373 记录管线轴、半径、地下室包围盒，检查地下水、稳定性、净距并关联环境房间。无下行楼梯与可走洞室承诺 |
| 星球、地表、碰撞、整组流送 | 已有部分实现 | engine/planet/topology.cpp:13–39、engine/planet/lod.cpp:23–33、engine/terrain/surface.cpp:142、189–197、engine/terrain/collision.cpp:5、41、engine/streaming/tiles.cpp:80、190–219 实现球面分块、表面采样、射线接触和成组切换。未见全星球可编辑体地层 |
| 聚落三级流送 | 已有部分实现 | S/regional_stream.hpp:8–33、70–78、S/regional_stream.cpp:24–58、105–156、222–280。单流 3 km 内局部、250 km 内区域，缓存 4 页，RegionalSet 最多 5 格。R/civilization_session.cpp:292–314 维护焦点请求。任务持久状态尚无跨页所有者 |
| 世界、测区、街区坐标 | 已有部分实现 | engine/world/coordinates.hpp:9–34 按整格和双精度余量拆分。engine/planet/coordinates.hpp:33–57、game/settlement/planet_anchor.hpp:8–31 和 game/settlement/xiangzhou_site.cpp:51–55 处理相对渲染、切平面与街区刚体转换。车辆仍存局部 float |
| SDF、CSG、Dual Contouring | 已有部分实现 | engine/hillside/r2/sdf_dc.hpp:36–59、97 及engine/hillside/r2/sdf_dc.cpp:62–86、166、233、645–672 有定向盒锐减、平滑并、Hermite、QEF、分块提取。engine/hillside/building.cpp:86–117、game/hillside/generate.cpp:424–430 和 game/settlement/walkable_terrain.cpp:17–18 已使用局部场地能力 |
| StylePack | 已有部分实现 | game/hillside/style.hpp:8–28、game/hillside/style.cpp:338、R/hillside_view.cpp:114、R/highrise_models.cpp:162 有 UrbanModern、RuralCabin、CoastalVilla 和陈设网格，未提供工业风格包 |
| 可开挖地层、持续变形、地下换乘及开采职业 | 尚未实现 | 对照 engine/terrain/surface.cpp:197、S/utilities.hpp:51–65、engine/persistence/world_save.hpp:18–45，未发现体块编辑、矿层开采与持久化链路 |

### 3.3　角色、步行、车辆、任务与存档

| 能力 | 状态 | 源码证据与边界 |
|---|---|---|
| 已适配住宅的进出、门窗、楼梯、照明、空气 | 已可游玩 | S/interior.hpp:164–167、S/interior.cpp:26、92、291–338，engine/physics/interior_motion.cpp:243–270，game/gameplay/neighborhood.cpp:65、267、324–335，R/home_view.cpp:85、121–124。tests/interior.cpp:105、251 的往返和通风读档通过，146、183 的固定地址失败 |
| 房间家具 | 已有部分实现 | S/furnishing.hpp:43、S/furnishing.cpp:86、143、177、265、301、354、390 生成起居、卧室、书桌、厨卫和店面陈设，未定义设备工艺接口 |
| 坡屋、高层、综合楼和店面步行 | 已可游玩 | game/settlement/walkable_plan.hpp:10、game/settlement/walkable_plan.cpp:35–73，game/shop/scene.cpp:188–214 生成咖啡馆、商店，R/highrise_view.cpp:307–327 连接导览和手动控制。tests/shop_graphics.py:21–33、tests/walkable_graphics.py:52–56 检查进门和换楼 |
| 行星落地、实测街道与室内交接 | 已可游玩 | R/planet_session.cpp:242–304、435–479，R/planet_city.cpp:18–49、127–169，game/settlement/walkable_walk.cpp:63–77、187–218。整平副本会移除被核心街区替代的建筑，M1 选址必须核对保留集合 |
| 两型小车与驾驶 | 已可游玩 | game/vehicles/vehicles.hpp:9–29、47–64、71–113 四轮支承、抓地、转向与 OBB 分步碰撞。game/settlement/planet_roam.cpp:229、276–292 给出走行面和占用。game/xiangzhou/car.cpp:590、R/walkable_view.cpp:638–655、714–726、859–887 接上下车、驾驶、视角与回放 |
| 角色定制 | 已可游玩 | game/character/creator.cpp:86–99、game/character/model.cpp:75、152–168、R/walkable_view.cpp:671–715 接参数、骨架、GLB 和视角。角色关节不能直接代表工业机器人 |
| 香洲三条任务 | 已可游玩 | game/quests/quest_manager.hpp:10–51、94–106，R/walkable_view.cpp:553–557、610–631、799–837。咖啡配送、办公楼签到、驾车检查点停车有明确完成事件。tests/xiangzhou_graphics.py:15–32 检查三条回放 |
| 统一世界档 | 已可游玩 | engine/persistence/world_save.cpp:21–22、222、265–281、338–355、396–414，R/planet_session.cpp:108–118、684–707。写 OMG-WORLD-2，读 OMG-WORLD-1/2，v2 增天气演替。含探测、人物、任务、街区、车辆、房间空气及门窗，代次及校验防陈旧写。tests/world_save.cpp:123–136 验证 v1 迁移 |
| 局部住宅与香洲档 | 已有部分实现 | engine/persistence/home_save.cpp:20、157、209、393–398 的 OMG-HOME-1 与 game/xiangzhou/profile.cpp:44–54、63–88 的 OMG-XIANGZHOU-3 分属不同入口。香洲兼读 v2 的 22 项，v3 写 24 项外貌、视角及任务，不含车位和脚点 |
| 探测、文明配方、地块增量 | 已有部分实现 | engine/persistence/planet_state.cpp:95、126 的 OMG-P4-1 双槽检查点，S/replay.cpp:18–31、115 的 OMG-CIV1 版本配方，S/edits.cpp:61–63 的 CITY1 拆除和颜色记录。均未承载工资和库存 |
| 工业路线、乘车及半成品读档 | 尚未实现 | engine/persistence/world_save.hpp:18–45 与 game/quests/quest_manager.hpp:28–35 无乘车附着、工件所有权、支付键或工单阶段 |
| 硬件实机长时帧预算、完整路线的可达率 | 未验证 | 本轮只测 CPU 离屏基线与现存测试。未用目标显卡或运行尚未实现的 M1 路线 |

缺项按 engine/、game/ 及相关 tests/、tools/ 的符号和调用关系核对，重点检索 Factory、commission、transit、railReserve、bus、freight、robot、workpiece、workstation、inventory、ledger、payroll、SDF、CSG、StylePack。环境水量 inventory、建筑栏杆 rail、道路桩号 station 不计入库存或客运。

## 4　M1–M8 共用架构约定（拟采用）

### 4.1　空间、时间与所有权

1. 单位为米、秒、弧度。持久位置用双精度行星坐标 P 或稳定父对象 ID 加双精度局部位姿。沿用 PlanetFrame 做世界与球心平移，Tangent::at(up × radius) 定义测区原点 O 和东、北、上正交基 B。测区坐标 L 满足 P = O + B·L，逆变换 L = Bᵀ·(P − O)。海拔进 L.z，不能再叠一次地表高度。格地址用于索引，禁止从 GPU float 反推世界位置。
2. 街区用 PlanetAnchor 双向转换。测区建筑沿用 S/interior.hpp:141–160 的 Plan::world/local。街道偏航从 +X 逆时针，行星航向从北顺时针，按 planetHeading/localYaw 转换。车体 +X 前、+Y 左、+Z 上，使用包含偏航、俯仰和侧倾的刚体变换 T。上车在同一 tick 取 q = T⁻¹·L，乘客、眼点、座位、车门和碰撞均随 T·q 更新，下车以开门侧落脚点实测地面，保留朝向。车内行走只改 q。机械臂沿车间基座串联六个关节变换。
3. 浮动原点只影响呈现和近场计算。帧开始冻结同一相机原点，世界点先在 double 中相减，再以 relativeFloat 传 RHI。切区在固定步边界统一换基，速度只旋转，当前与上一帧姿态、相机和碰撞一起换基。重定位不得改变静态 ID、路程、库存或关节角。测赤道、极区、跨面、负格边界、车内外往返及长途换原点。
4. 沿用 engine/core/frame_clock.hpp:10–21 的固定步，M1 按 60 Hz 整数 tick 记录班次、停靠和工序。暂停不推进世界 tick，天气倍速和渲染帧率不参与计薪。固定步依次消费输入、发布供给和道路事件、更新车辆与乘客、推进机台、处理验收交易、发布只读视图。流送作业只产出不可变几何与规划，持久世界持有动态增量。退页不删除工单，重新发布不再发料。

### 4.2　稳定身份与金额

- 静态键固定为 `(world_seed, region_id, parent_id, object_type, local_id)`。沿用 S/model.hpp:10–20 的 uint64_t derive。新对象按 `r = derive(world_seed, RegionDomain, region_id)`、`p = derive(r, ParentDomain, parent_id)`、`id = derive(p, object_type, local_id)` 派生。域号显式登记并冻结，region_id 使用区域稳定 ID，local_id 来自生成规则的槽号或拓扑键。禁用数组下标、加载顺序、浮点坐标、指针或容器遍历次序。保留已有建筑、道路和 Plant 域 940、预处理域 941 的旧 ID，仅给新增子对象派生键。生成时发现重复、保留值或缺父对象即报错，保留完整键用于诊断。
- 动态任务、订单、运行班次、新建聚落及结算记录使用独立动态命名空间和世界内持久单调 uint64_t 序列。单写者按 tick、来源 ID、来源事件序排序后分配，从 1 开始，删除不回收，耗尽报错。存 nextSequence，读档验证大于所有已发号。结算重试使用原业务键，不重新取号。程序生成的原始聚落仍沿用静态身份。
- 货币用 int64_t 分，1 元 = 100 分。玩家工资严格采用**按合格任务单位计件制**（禁止计时工资、日薪、考勤、固定班次、每日上限、挂机或时间加速计酬；NPC 排班与玩家计件结算彻底隔离）。任务单价 B 分/任务单位（例如“一批含 100 件零件”若任务单位定义为 1 批，则该批验收合格仅计 1 次合格任务并发放 1×B），合格单位数 N，质量 Q、技能 S、难度 D 均为非负整数基点，10000 为 1 倍。单次收入分子 A = B × Q × S × D，分母 M = 10000³，总收入为各已验收合格任务单位单次收入之和。用检查溢出的宽整数依次相乘，统一在每个验收单位结算时舍入一次。取绝对值整除，余数 ≥ M/2 则商加 1，最后恢复符号，取最近整数，恰好半分时远离零。金额或余额越界时整笔失败，无部分写入。例如基础价 15000 分（150.00 元）× 10 批 × 质量 12000 × 技能 10000 × 难度 10000 / M 得 180000 分（1800.00 元）并记 10 次合格任务；单批 100 件基础价 15000 分、全 10000 基点只到账 15000 分并记 1 次合格任务。退款按原入账额反向记账。职业晋升按各职业独立累计合格任务次数：Lv.1 学徒 0、Lv.2 初级操作员 20、Lv.3 熟练操作员 100、Lv.4 高级技工 300、Lv.5 技术员 800、Lv.6 工程师 1500、Lv.7 高级工程师 3000、Lv.8 专家 5000，晋升不依赖时长或出勤。
- 付款唯一键为（玩家 ID，任务实例 ID，验收单位 ID），返工次数不进入键。合格入库、任务完成、雇主扣款、玩家入账、合格次数递增及回执同一事务提交，分录合计为零。重复提交返回原回执，键相同内容冲突则报错。拒收不发薪，废料与返工流向显式记录。

### 4.3　存档演进

- 拟以 OMG-WORLD-3 为统一外层。保留 v1、v2 独立解码与原校验，先校验再迁移到内存，旧世界确实没有的业务集合明确初始化为空。只读加载不改文件，首次成功保存写新代，原有效字节保留为 .prev。旧版不要求能读取新档。当前解码拒绝尾随字节，不能在 v2 尾部偷加字段。
- 外层含世界定义、配方版本、区域与布局指纹、tick、代次、nextSequence 和整体校验。每段有固定类型、版本、长度及校验。按业务接入 Industry/1（库存、在制品、夹具、关节、故障与资源）、Employment/1（合同、任务、订单、验收）、Transit/1（路线、班次、车辆、停靠、乘客父引用和局部姿态）、Economy/1（账户、分录、幂等回执）、Underground/1（体块编辑、设施、连通及环境增量）。未实现模块不提前造空实现。
- 同一固定步冻结所有段，按稳定键序列化。沿用锁、代次与 sourceChecksum 比对、同目录临时写、同步、改名、目录同步。未知版本、错世界、重复键、缺必须段、坏引用和守恒失败明确拒绝。仅沿用已定义的损坏代次恢复流程，不以备份绕过有效但不兼容的内容。完整加载后再发布，禁止按阶段重播已经扣料或计薪的事件。
- OMG-P4-1、OMG-HOME-1、OMG-XIANGZHOU-3、OMG-CIV1、CITY1 保持各自入口与职责。迁移测试应同时更新 tests/world_save.cpp:123–136、186 和 tests/planet_unified_m2.py:37–54 对现行魔数及未知将来版本的断言，保留旧档固定样本。

### 4.4　按首个真实调用引入模块

| 拟用目录 | 职责和接口约束 |
|---|---|
| engine/geology | 从 planet/terrain 同一采样位置和种子派生地层、岩性、矿体、含水层与稳定性，供开挖和基础使用 |
| engine/underground | 消费地质和 Utilities::underground，复用现有 SDF/CSG、Dual Contouring，统一开挖、碰撞、洞口、排水和通风连通 |
| engine/architecture | 复用 Building、Envelope、Plan、StylePack，增加厂房净空、出入口、消防通道、设备锚点、空间占用与装配约束 |
| engine/industry | 按 Plant.id 引用 S/industry.* 的投运结果，拥有配方、工件、工位、机器人周期、质检和库存。件/小时由节拍计算，无第二套厂房或市政容量表 |
| engine/energy | 以 Utilities 网络、Feed.terminal 与预处理余量为唯一设计来源，给出有时间戳的可用配额、故障与恢复事件。动态分配变化复用或抽取原投运计算，不复制阈值 |
| engine/transport | 复用 Graph、AccessNetwork、Alignment 和实际铺装，维护道路约束、站台、班次、车辆、乘客和货运交接。预留走廊只作候选 |
| engine/economy | 统一整数金额、账户、双边分录、结算唯一键与回执，接收已验收结果 |
| engine/employment | 岗位、资格、技能、玩家计件任务状态机、验收、返工与独立职业晋升（Lv.1–Lv.8）；明确分离 NPC 班次与玩家计件结算。引用行业结果和工资规则，不直接写余额 |
| game/ 与 engine/persistence | game 负责场景装配、输入、HUD、音画与用例编排，持久化负责版本边界。跨域传稳定 ID 和明确结果，避免底层依赖具体界面或 Vulkan |

§5.2 贯穿各阶段。CLI、资产、存档及系统 API 只在真实边界验证一次。无候选、路阻、尚未加载、缺料、等待、拒收分别用 optional 或有类型的状态。内部无效枚举、非有限 dt、丢失必需地标、非法状态跃迁用断言或明确异常。生产者负责净空、线路和布局正确。禁止下游虚设坐标、钳位、跳步、拿空操作当成功或用 bool/NaN 混淆错误和正常结果。只在回滚或清理后重抛，保留诊断。

## 5　路线图和计数口径

以下为 M0 根据首条路线拟定的阶段拆分。阶段完成看可重复的退出条件，不按文件数、模型数量或演示镜头计进度。

| 阶段 | 交付范围 | 退出证据 |
|---|---|---|
| M0 项目基线与架构审计 | 固定提交、源码证据、远端基线、统一约定、M1 工作顺序 | 完整保留通过与失败记录、截图及资源回收核查。失败列为基线欠项 |
| M1 第一条完整可玩路线 | 一处可入住宅、双向公交与双站台、一座自动化车间、原料/成品仓、一台六轴工业机器人、领工/装夹/加工/验收/计件结算/返工/暂停/故障恢复/存读档/返程回家 | 正常、拒收返工、断电/断货运/缺料/故障恢复和存读档重放都能回家，全部计件结算规则测试通过，物料与账款守恒 |
| M2 写实建筑与工业园生成 | 模块化六层建筑结构、立面、室内、厂区布局、工业设备资产库、地区风格、材料老化、真实人行与物流通道、多产业/多规模工厂原型（含高完整度自动化汽车制造厂起点） | 多种地块与128种子重建一致，室内到货位、出口、设备操作与检修通道均可达，近远几何与碰撞对齐 |
| M3 地质、自然洞穴、人工矿井与地下科研设施 | 三维地质与17种矿床、≥3类自然洞穴、露天/地下矿井与矿石运输、地上科研建筑与B1–B5地下科研园区、统一三维地下空间占用与冲突处理、SDF/CSG/DC地表衔接 | 地上地下连续行走，跨块切面无裂缝无穿模无漏光，开采差量持久化，矿工与研究员计件任务可验证 |
| M4 能源、工业生产与供应链 | 8类发电设施与分级电网、供水/排水/市政联动、核心跨行业供应链与物料守恒、缺料/断电/故障传导与恢复、≥3种职业自由切换与独立进度 | 从原料到产品逐批追溯守恒，断电/断水/缺料/满仓可传导和恢复，已结算收入不受停产影响，多职业切换进度独立 |
| M5 完整工业城区与城市公共交通 | 约 10×10 km `study-industrial-city` 样区（≥5住宅小区、3商业街区、2工业园、汽车/机械/食品厂、电厂、地上/地下科研、3自然洞穴、1矿井）、3条公交线、1条地铁线（含站厅/站台/列车/换乘）、货运铁路与初步高铁站 | 实测步入地铁与公交换乘，跨页不丢车和人，错过班次可候车，站台与车门连通，货运交付与入库一致，高铁站未通车前显式标注 |
| M6 城际铁路与高速铁路 | 至少连接两座真实城市的普通铁路与高速铁路、轨道调度、客运/货运列车、玩家乘坐与驾驶计件职业（公交/地铁/高铁司机交接）、跨区域预加载与移动列车内存档恢复 | 实体列车跨城运行，车内行走/入座/窗景连续无漂移，中途存档与交接不产生NPC代跑计薪，跨区预取无掉出世界 |
| M7 航空、机场、港口与跨大陆运输 | 匹配城市规模的机场与航站楼/廊桥、实体民航飞机完整起降巡航、渡轮/客货轮与港口集装箱装卸、跨大陆与跨海洋行程、可选时间加速（不增加工资与计件） | 航站楼登机→飞行→目的地接驳实机贯通，高空行星与云层LOD连续，渡轮/港口装卸可用，时间加速保持经济一致且零挂机发薪 |
| M8 完整工业文明与长期运行 | 补齐全部16行业、≥100种功能差异化建筑原型（12大类）、全部15种首批职业与全部交通方式、多城市产业分工与跨大陆贸易、五级模拟精度与长期经济/存档兼容、性能调优 | 全链回归、128种子不变量、长时存档与内存安全通过；在目标硬件（CachyOS + GTX 1050 Ti 4 GB）独立实测固定路线并报告 P50/P95/P99、显存、RSS、流送与物理/AI耗时 |

### M0 可复核的能力计数

以**本路线登记的种类**计数，不把遍历到的实例、设计岗位数或车辆型号重复相加。首批登记建筑为住宅、自动化车间，行业为自动化加工，职业为机器人操作员，交通为步行、小汽车、公交、轨道。小汽车是既有回归参照，轨道列入后续阶段。后续扩表先写明新增种类和证据。每列按同一类别去重，只算已经达到该列条件的种类。

| 范围 | 已登记 | 已实现生成 | 已进入运行时 | 可进入 | 可交互 | 可完成任务 | 已通过测试 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 建筑 | 2 | 1 | 1 | 1 | 1 | 1 | 0 |
| 行业 | 1 | 0 | 0 | 0 | 0 | 0 | 0 |
| 职业 | 1 | 0 | 0 | 0 | 0 | 0 | 0 |
| 交通方式 | 4 | 2 | 2 | 2 | 2 | 2 | 0 |

“已登记”只表示本表纳入追踪。“已实现生成”需完整生成该种类的实体或服务，Factory 外壳和岗位容量不算自动化车间和职业。“已进入运行时”要求进入实际更新循环。“可进入”按建筑进门、行业进场、职业上岗、交通切入步行或进入车辆计。“可交互”要求输入改变状态。“可完成任务”允许现有任务，住宅按送达公寓门、步行按取送、汽车按沿海驾驶停车计（R/walkable_view.cpp:799–837）。最后一列专计**该种类在工业路线中的端到端验收**，M0 尚无此测试，现有住宅有 HomeSession 部分用例和 runtime.interiors 通过，步行与汽车有 runtime.xiangzhou、planet.roam、xiangzhou.vehicle_stream 通过。规划数据独立计量，4 个样区 54 座厂房有 32 座设计可投运，已核实可进的自动化车间为 0。

## 6　M1 实施蓝图（M0 时的计划）

### 6.1　先固定唯一入口与真实地点

M0 选定的入口如下。M1 已接入，另有聚落别名。

```bash
build/release/omg_runtime --planet --play --study industrial-city --world-save build/industrial.world
```

选择行星入口以复用街区、外部气象、车辆、角色和统一世界存档。现有 `--settlement study-manufacturing` 可检查工业测区。直接拼接 `--settlement study-industrial-city` 和 `--planet` 会在 R/main.cpp:417–421、558–559 冲突。M1 不另建独立演示程序。

1. 在 R/main.cpp、R/runtime.hpp 一次解析新增 --study，限定 --planet --play，固定样区与显式种子、中心、外部城市配方、其他场景、非固定路线互斥。没有 --study 时保持旧行为。以 S/scenarios.hpp:25 的 manufacturing 配方为初始输入，industrial-city 选择该配方和通勤目标，避免复制一份城市参数。把配方身份纳入世界档。恢复同一槽必须匹配，不能把普通档当工业档。
2. R/civilization_session.cpp:12–19、124–159、306–312 在新游戏选择该配方**区域中心的稳定 Place ID**，避免默认落到全球最大城市。请求完整区域测区和 Networks，保留租约，不用单街块请求（S/stream.cpp:7–12）。在 R/planet_session.cpp:248–275 交接前确定候选，并在 R/planet_city.cpp:21–49 整平与建筑替换后核对可达面。工业地标必须在最终场景保留，不能只在原快照存在。
3. 对可投运 Plant、可入住宅、两端站台与返程回转路径做联合选址。先筛完整几何、站台落脚、入口净空和实路连通，再按步行距离、行车时间、稳定 ID 排序。无解报告候选及拒绝原因，修正场址、道路或地块生成约束，禁止删掉必需环节、传送或换到未声明的样区。首个验收产物是可重复导出的住宅 ID、厂 ID、站点 ID、双向边序列、门槛与最小净距。
4. 在改动前复现第 2 节已知失败，分别跟踪。优先查明地址与室内选择条件，保留原断言与失败证据。M1 新场景不得依赖硬编码旧地址。后续验证按相同提交、工具链和命令做差异比较。

### 6.2　按可运行增量交付

| 顺序 | 最小实现与接口 | 现场验收 |
|---|---|---|
| 1　家门到站台 | game/settlement 持有稳定地标，复用 Walker 或 Neighborhood 的实际步进、门和楼梯。初始脚点在可进入住宅室内。人行图连通住宅入口、人行道、过街处与站台，分离乘客区和车道 | 开门出屋，WASD 走到候车点，显示方向、下一班和当前车。阻挡时保留阻挡原因，不能隔墙上车 |
| 2　公交实体 | engine/transport 对 Graph 用 Vehicle 模式求路，按方向展开 Edge.line，补齐路口连续转弯、弧长、坡度和车道偏移。用轴距、前后悬、转向极限及扫掠包络验双向可行。扩展车辆规格与多点支承，固定步跟踪目标速度、制动距离和靠站误差。绘制同一辆车的车轮、车门、车厢、座椅和玻璃，碰撞随真实位姿移动 | 班次按发车、行驶、减速、停稳、开门、停站、关门推进。实路阻塞就停车并暴露阻塞状态。记录车辆 ID、路段、沿程距离、速度和门状态，禁止镜头插值冒充车辆行驶 |
| 3　登乘与到厂 | E 仅在同站、停稳、开门、距离和容量合格时登乘。乘客由地面切换至车体局部坐标，脚、眼、交互射线共享变换，窗外实时渲染同一街区。限制车壁穿透，门区受阻不得关门。到园区开门后检查站台落点，解绑回地面 | 在转弯、上下坡、换原点时测车内相对位置与朝向。行驶中下车、站错侧或落点被占应明确拒绝。下车后可步行穿过园区入口 |
| 4　可进车间 | engine/architecture 从保留的 Factory 外壳派生专用车间平面，接到 Neighborhood 的平面解析、场景绘制、碰撞和存档。单独求高净空和门洞，避免简单删除 S/interior.cpp:186 的排除条件。分物流门与人员门，划出原料、成品、返工、装卸、工位、示教器、护栏与检修区 | 经真实门槛进入，站在人员区可查看投运原因、水电排量、原料可用/预留、在制、待验和成品。E 操作工位与机器人，距离外、遮挡、护栏内启动均有明确结果 |
| 5　领工与装夹 | engine/employment 发布带工艺、工件、夹具、容差、单价和验收条件的订单。领单冻结规则版本和费率，选择库存内唯一工件与适配夹具，原子预留。取料时只发生一次可用到在制的转移，操作者确认装夹并闭合联锁 | 选错夹具禁止启动且不耗料。重复领工不得再占库存。按件追踪位置与归属，查看面板能解释每一件物料去向 |
| 6　六轴周期 | engine/industry 把基座、六个旋转关节、连杆、末端夹爪构成父子链。每关节定义轴、零位、限位、速度和加速度，按固定步插补可行关节轨迹并用正运动学计算工具中心点。抓取、转运、夹紧、加工、放件、回零共享渲染与碰撞变换 | 夹爪闭合且位姿匹配才转移工件父引用。检查关节限位、末端误差、护栏和扫掠碰撞。越限或工具不可达不能跳到完成态。M1 仅承诺运动学周期 |
| 7　质检与结算 | 周期产物先入待验区，按配方、加工记录和实测误差判定。玩家提交合格件触发第 4 节唯一交易，HUD 展示数量、倍率、金额、余额和账本回执。超差件带原因转返工，复用工件身份，返工后重新提交 | 首次合格只生成一件成品和一笔工资。故意用可加工但超差的偏置触发拒收，改正后返工，拒收阶段零工资，最终只计薪一次 |
| 8　回程 | 工位释放后走到返向站台，按返程班次乘同一交通系统，在住宅站下车，开门入户。返程使用已验证的实际道路和回转段 | 终点须为起始住宅内部，任务留下验收回执、库存差额、往返车程和入户事件。到站或付钱均不能提前宣告全路线完成 |

### 6.3　状态、故障和恢复测试

建议工单主链为 `Offered → Claimed → Reserved → Clamped → Running → AwaitingInspection → Accepted → Settled`。拒收走 `AwaitingInspection → Rework → Clamped`。Accepted 到 Settled 由一次交易提交，不向存档暴露半笔工资。暂停为独立原因集合，保留原阶段、阶段内 tick、关节角与速度、抓持者、夹具锁、在制件、已消耗资源和订单。多原因并存时只有最后一个阻碍解除才可继续。

| 注入点 | 预期行为与验收 |
|---|---|
| 断水、排水或预处理余量不足 | 由真实终端配额事件触发，保留在制品，暂停耗水工序。恢复配额后续做，核对用水、处理量、残余与未处理量，不允许超排 |
| 断电 | 安全停机并保持夹持状态，冻结周期计数。恢复供电、检查联锁、确认复位后续做，不重复抓取或计产 |
| 货路封闭、装卸位占用 | 让同一 freight 边或 loading 场地不可用，挂起依赖交付的工序与运单，库存不凭空增加。恢复后以交接 ID 一次入库，验证重复到货事件 |
| 缺料、满仓 | 缺料保持等待且无负库存，补货后才可预留。满仓保留待入库实物，腾位后只过账一次 |
| 设备故障与人员闯入 | 中止运动，显示故障来源，维修或撤离后经复位恢复。断电和故障同时存在时只恢复一项仍不得开机 |
| 中途暂停、保存、关闭进程、重读 | 分别在乘车、取料后、机械臂半程、拒收后、提交前后、返程保存，重复加载和提交。与相同 tick 的无中断运行比对车次、局部位姿、工件父引用、库存、工单、nextSequence、余额和唯一回执。磁盘写失败不得显示已持久化 |
| 越界与错误 | 测错误版本、损坏主档与有效 .prev、陈旧写、错世界、重复 ID、缺地标、非法工序和金额溢出。错误不得变成“无货”“尚未加载”或发薪成功 |

### 6.4　执行顺序与完成门槛

- 先增加可重复的选址和双向路测，再打通实体公交与入厂，随后接机台、工单和结算。每次新增可变状态同时接入快照与恢复，最后串联全程。对制造业样区重建、输入逆序、不同工作线程数、退页重载比对 ID、拓扑和结果。
- 拟登记 CTest 组 `industrial.site`、`transport.bus_roundtrip`、`industry.robot_cycle`、`employment.rework`、`economy.piecework`、`industrial.outages`、`industrial.resume` 及串行 `runtime.industrial_commute`。这些名称在 M0 不存在。运行时回放走相同输入与固定步，无头测试不能直接改任务进度、切镜头代替位移或用等待超时表示通过。
- 记录起居室、住宅站、行车窗景、园区下车、工位、六轴抓取、拒收、验收回执和回家截图。逐张检查穿透、视线、车门、关节、接触和 HUD。核对工件流转守恒，初料与到货总量等于可用、预留、在制、待验、返工、成品、废料及已发货之和，各状态互斥。
- 回归第 2 节全套命令，另跑旧档迁移、固定步确定性、跨页和内存安全用例。按等长路线分开报告加载、正常帧、上车、进厂、保存和恢复长尾。目标卡需独立复测。通过条件为真实输入能往返、合格件一次结算、失败可恢复、旧档可读且无新增回归，未消除的旧失败必须逐项披露。

## 7　M1 首条路线实测与交接

### 7.1　开始游玩

在有窗口和 Vulkan 的构建机上，从仓库根目录运行下列任一命令。两条命令共享同一工业存档。重建后请使用新工业槽，保留原档。第一次使用新文件名，后续继续原档。不要混用两个入口或指定其他种子和城市配方。

```bash
build/release/omg_runtime --planet --play --study industrial-city --world-save build/industrial-b1.world
build/release/omg_runtime --settlement study-industrial-city --play --world-save build/industrial-b1.world
```

| 地点 | 实际操作与反馈 |
|---|---|
| 住宅 | WASD 步行，方向键或按住左键拖动转头。靠近门按 E 滑开，沿人行坡道到 B1 站牌。HUD 显示方向、距离和预计到站秒数 |
| 去程 | 对准前门，在车停稳并完全开门时按 E。走进过道后按空格入座，再按一次起身。行车中可在过道走动、看窗外。到 WORKS 站后走回前门，按 E 下车 |
| 车间 | 步行至 M01 人员门，按 E 进门后接近护栏前的示教台。HUD 列出批价、预计收入、质量、库存、联锁、职业和钱包。E 领单，R 循环选工件，E 预留，F 循环选同号夹具，E 装夹，E 启动。夹具不匹配时保留预留，重新选夹具 |
| 验收 | 等待 INSPECTION 后按 E 提交。首次想体验拒收时在装夹前按 O，把偏置从 0 切至 90 μm。超出 50 μm 公差会进入 REWORK，收入为零。按 O 校正，E 重新装夹，E 启动，待验再按 E。合格即到账，按 Enter 开关最近 9 笔账单 |
| 停机与恢复 | 工位上 J 切换手动暂停，X 放弃。G、H、L、C、V 分别切换电、水、排水、货运可用性和设备故障。左方括号补一批，右方括号发运一批成品。穿过护栏开口触发安全停机，退出后检查所有暂停原因。机台暂停期间公交继续运行 |
| 回家 | 结算后可以立即离开。无活动工单时 Tab 可切换职业，司机当前显示无订单。走回站台，坐 B1 到 HOMES，下车返回原住宅。若门已开，直接走入 |
| 存档 | F5 保存，F2 恢复。指定世界槽时，结算成功和正常退出也保存。普通行星档与工业档分开使用，模式不符会报错 |

### 7.2　实际集成及与蓝图的差异

两种参数在同一个运行时分派到工业视图。该视图直接持有制造业测区快照，复用道路、市政、地形、建筑网格、植被、输入、固定步、Vulkan 和世界档。这样选址时校验的道路与画面中的道路来自同一次生成。当前步行范围为两座室内、两条进站通路和站台。普通行星飞行与街区流送会话尚不能无缝切入此视图。

| 能力 | 状态 | 实现与依据 |
|---|---|---|
| 双入口和真实输入 | 已可游玩 | `game/runtime/main.cpp:29–35,325–342`、`game/runtime/runtime.hpp`、`game/runtime/runtime.cpp:76–77,129,164–165`、`game/industrial/view.hpp`、`game/industrial/view.cpp:159`。入口共用一个配置，窗口和回放均调用 `Commute::step` |
| 联合选址与建筑 | 已可游玩 | `engine/architecture/workshop.hpp`、`workshop.cpp:7,16,43,110`、`game/industrial/rooms.cpp:7,52,125`。完整生成 manufacturing，筛选已投运 Plant 对应 Factory 与 House/Apartment，使用原建筑 ID、基底、轮廓、入口和装卸区方向。检查地面、门洞、通路、其他建筑与双向车行包络。按两段车程加步行距离、住宅和工厂 ID 取最小值。无解报错。独立室内保留原 `engine/settlement/interior.cpp:186` 规则 |
| 车间与货位 | 已可游玩 | 厂房高至少 5.8 m。人员滑门、步行地板、原料与成品架、检验返工台、工作站、示教器、检修通道及安全护栏。物料按批显示，质检与返工由同一工位提交 |
| 货门 | 仅有视觉代理 | `game/industrial/rooms.cpp:125` 按装卸侧绘制独立卷帘门，未实现开门驶入或货车对位 |
| 双向 B1 与车体 | 已可游玩 | `engine/transport/bus.hpp`、`bus.cpp:13,70,103,119,139,169–237`。在宽度至少 8 m 的道路图以 Vehicle 分别求两程，展开有向折线，用车道偏移、三次曲线和地形采样形成绕街回转。每个样本检查坡度和车体两侧各五点。限速 6 m/s，开关门各 54 tick，停站 900 tick。阻挡时停车或保持开门。`game/industrial/machines.cpp:22`、`view.cpp:39` 绘制车轮、车体、活动门、地板、座椅、扶手、车窗和方向牌 |
| 车内附着与步行 | 已可游玩 | `game/industrial/commute.hpp`、`commute.cpp:74–142,284–366`、`engine/transport/bus.cpp:254`。站点、开门、速度、距离、通道和落点均参与登乘。上车计算 q = T⁻¹·L，跨门 36 tick，入座 24 tick。车内改局部脚点与偏航，眼点和朝向随车体更新。用双精度减去眼点后送渲染。车体包围盒参与地面步行碰撞 |
| 投运、库存与联锁 | 已可游玩 | `engine/industry/line.hpp`、`line.cpp:4,9,17,36,149`、`game/industrial/commute.cpp:143,312`。沿用 `engine/settlement/industry.*` 的 Plant.id、投运结论和水电排供需，无第二套产能或市政表。原料初值 12 批，成品容量 12 批。初料 + 到货 = 可用 + 预留 + 在制 + 待验 + 返工 + 成品 + 废料 + 已发运。放弃退回未耗预留，已加工物料转废料，保留此前收入 |
| 六轴加工 | 已可游玩 | `engine/industry/robot.hpp:10`、`robot.cpp:18,32,41,58,63,71`、`game/industrial/models.hpp`、`machines.cpp:137`。基座依次串联 J1–J6、腕部、夹爪和抓持件。60 Hz、10 段五次插值共 1080 tick，运行 18 秒。校验三个工装接触点、TCP 朝向、限位、速度、加速度和全程可达范围。渲染与连杆胶囊碰撞共享正运动学。采用示教轨迹，未做任意目标逆解和力控 |
| 操作员与计件结算 | 已可游玩 | `engine/employment/tasks.hpp:9–73`、`tasks.cpp:3–60`、`engine/economy/piecework.hpp`、`piecework.cpp:5,21,39`、`game/industrial/hud.cpp:5`。按第 4.2 节执行。领单冻结基础 15000 分、难度 10000 基点和技能，技能从 10000 起每升一级增加 500 基点。每批 100 件，合格一次加 10 XP、合格数加一。职业等级按 0/20/100/300/800/1500/3000/5000 划分。考试位图独立。无计时工资、固定班次、出勤惩罚、日上限或挂机收益 |
| 任务与账本 | 已可游玩 | 走第 6.3 节主链，接受和结清在一次提交内完成。返工复用实例，重新领单从持久 `nextSequence` 取新号。每批验收单位 ID 为 1。按玩家、实例、验收单位去重。宽整数逐次检查溢出，每单位只舍入一次，半分远离零。回执含正负对等分录，同键异额报错。账本支持幂等冲正，冲正和考试仅提供领域接口 |
| 统一世界档 | 已可游玩 | `engine/persistence/world_save.hpp`、`world_save.cpp:22–24,222–225,287–299,351–371,415`、`industrial_state.hpp`、`industrial_codec.hpp:17,84`、`game/industrial/commute.cpp:13,38,74`、`game/runtime/planet_session.cpp:110`。v3 在天气后区分普通行星与 `industrial-city/1`。同一固定步保存布局、公交、乘客、库存、关节、服务、故障、任务、职业、双边账和序列。抓持关系由周期恢复。单一工业记录共用外层校验与锁、代次比较、同步、原子改名及 .prev，避免分段恢复产生半笔交易。保留 v1/v2 校验读取，首次重存升级。未拆分独立领域文件 |
| 跨设施供应链与司机 | 已有部分实现 | 故障输入改变终端配额或货运状态并实际阻断生产，补货和发运改变库存。尚无跨厂运单、货车调度、动态管网求解。BusDriver 有独立进度槽，可切换，未派工 |

稳定身份从现有测区布局和建筑父键派生，新增域 1200–1203 依次用于交通命名空间、站点、线路、车辆。实测布局 `6840592562488491575`，住宅 `6789018184836794220`，Plant `5860600741676379642`，Factory `10264349984045618178`，线路 `6967046509602471260`。去程 340.697 m，回程 349.626 m。以上为生成结果，未作为场景坐标或选址常量。

### 7.3　构建、回归与存档证据

沿用第 1 节 HEAD，加上本次工作树。脚本先在本地封装源码，启动后在 Colab 校验传输摘要，构建、测试、下载证据，最后用 `trap '/root/.local/bin/colab stop -s omg-build || true' EXIT` 停机。全量运行包含三项已知失败，会返回非零。脚本、证据和图片在 Git 忽略的 build 下。

```bash
bash build/colab-cache/run_m1_burst.sh full
bash build/colab-cache/run_m1_burst.sh quick
/root/.local/bin/colab sessions
```

远端根目录为 `/content/my-game`。全量命令如下。定向构建在 `-- -k 0` 前加 `--target omg_industrial_tests omg_runtime omg_world_save_tests`，按脚本的 `-R` 表达式运行 11 项。

```bash
export SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy
cmake --preset release -DCMAKE_CXX_COMPILER=g++-14 -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset release -j 8 -- -k 0
ctest --preset release --no-tests=error -j 8 --output-on-failure --output-junit /content/my-game/evidence/ctest.xml
```

| 范围 | 构建 | 总数 | 通过 | 失败 | 跳过 | 实测 |
|---|---|---:|---:|---:|---:|---|
| M0 对照 | Release | 423 | 420 | 3 | 0 | `build/colab-cache/m0.GKbdAg/evidence/ctest.xml` |
| M1 全量 | Ninja 391/391 | 431 | 428 | 3 | 0 | 2586.43 s，gpu 标签 19/19。前置 9/9 另计 |
| 其中原有目标 | 同上 | 423 | 420 | 3 | 0 | 逐名比对 M0 XML，423 项状态相同 |
| 其中 M1 新目标 | 同上 | 8 | 8 | 0 | 0 | 图形回放 22.65 s |
| 最后一次定向复测 | Ninja 203/203 | 11 | 11 | 0 | 0 | 107.96 s，8 个新增和 3 个回归，gpu 标签 3/3 |

全量失败均为第 2 节原有目标，保留原断言。

- `CityMorphology.FrontagesKeepFullConflictAndSightEnvelopeClear`
- `HomeSession.StreetAndExposedSoilBothReachTheHillsideDoor`
- `HomeSession.CrossTheOpenDoorAndWalkAroundTheShelfToAWindow`

全量证据为 `build/colab-cache/m1.cCLbAM/evidence/`。之后调整 `game/industrial/machines.cpp` 车头上沿共面几何，并在 `engine/persistence/world_save.cpp` 初始化读取计数的局部变量以消除编译器告警。最后一次只重跑上表定向集，证据为 `build/colab-cache/m1.fiLDiB/evidence/`。各目录保留 `ctest.xml`、`LastTest.log`、`validation.log`、`replay.log`、`profile.csv`，上一级有 `console.log`。停机后查询返回 `[colab] No active sessions found on server.`

`CMakeLists.txt:266–291` 接入 omg_industry、omg_commute、omg_runtime、omg_industrial_tests 及图形测试。下表列出最后一次定向复测的判断依据。

| 目标 | 源码与已通过的断言 |
|---|---|
| industrial.site | `tests/industrial.cpp:26`，1/4 线程重建，反转建筑和投运列表，选址、线路和道路 ID 相同。实测门槛至站台连续可走，公交包络在路内，无投运厂时明确失败 |
| transport.bus_roundtrip | `tests/industrial.cpp:53`，双向到站，错站、关门、距离过大、阻挡和行驶中均拒绝。实测弯道、非零坡度和千万米量级换原点后局部坐标误差小于 10⁻⁷ m |
| industry.robot_cycle | `tests/industrial.cpp:119`，夹具错配、关节和周期越界、逐步 TCP 连续性、速度与加速度、碰撞、回零和物料守恒 |
| economy.piecework | `tests/industrial.cpp:146`，正负半分、乘积和余额溢出、重复与冲突键、双边冲正。空转 4 个模拟日不改变任何职业或账本数据。暂停 50000 步后完成与直接完成结果相同。100 件一批到账 15000 分、合格 1 次。质量 12000 基点的 10 批到账 180000 分、合格 10 次 |
| employment.rework | `tests/industrial.cpp:189`，拒收两次、合格后重复提交 10 次只有 1 笔、1 次合格。放弃释放预留，同模板再领不同号，旧键重试不增款。19 次后暂停、恢复、完成第 20 次升 Lv.2，考试独立，检查全部八级门槛 |
| industrial.outages | `tests/industrial.cpp:232`，电、水、排水、货运、故障和闯入叠加，清除最后一项才继续。满仓后发运、缺料后补货、停厂后保留 180000 分 |
| industrial.resume | `tests/industrial.cpp:284`、`game/industrial/replay.cpp:7`。去程乘坐、预留后、机器人第 314 步暂停、拒收后、合格提交前后及返程乘坐共 7 个检查点，通过保存和读取命令比对完整工业状态。切职业后乘车回家，截断主档、从 .prev 重建会话并重存。原职业合格 1 次，司机 0 次 |
| runtime.industrial_commute | `tests/industrial_commute.py:1`，端到端重放、画面、日志、账款、v3 文件头、别名新进程恢复到第 9 代、普通行星入口拒绝错档。检查 Vulkan 核心与同步验证 |
| planet.world_save、runtime.planet_unified、runtime.planet_unified_m2 | `tests/world_save.cpp:123–164,203`、`tests/planet_unified_m2.py` 等，保留 v1/v2 样本，验证旧代迁移、天气、备份、普通行星流程与未来版本拒绝 |

### 7.4　图形回放与性能

在新的存档和输出目录名下运行。下列命令输出 PPM，Colab 脚本按顺序无损转成 PNG 并拉回本地。每张图之间用相同的行走、视角、交互及存读档命令推进固定步，超时或状态不符即报错。八帧是八个取样时刻。

```bash
build/release/omg_runtime --planet --play --study industrial-city \
  --world-save build/industrial-replay.world --industrial-replay \
  --headless --validation --size 1280x720 --frames 8 \
  --capture-sequence build/industrial-seq --profile build/industrial.csv
```

| 项目 | 结果 |
|---|---|
| 验证环境 | Colab CPU High-RAM，8 vCPU，约 50 GiB RAM。全量 54,750,392,320 B，最终定向 54,750,384,128 B。Ubuntu GCC 14.2.0，Mesa Vulkan llvmpipe（LLVM 20.1.2，256 bits），API 1.4.318 |
| 运行时图形测试 | 最终 12.28 s，含回放、重新开档和错误入口测试。全量与定向均启用核心及同步验证，记录 0 条验证错误、0 条验证警告 |
| 八帧统计 | 全量轮平均 1311.705 ms，峰值 RSS 876164 KiB。最终轮平均 711.368 ms，中位数 288.799 ms，首帧 3743.39 ms，离屏初始化 1497.45 ms，日志 last_gpu_ms 263.570 |
| 最终内存和绘制 | 峰值 RSS 875172 KiB，profile 中 device_local_bytes 峰值 125293184 B，每帧 61–97 次绘制。软件设备本地分配量不能直接当独立显卡显存 |
| 解释范围 | 包含启动、资源上传、两张图之间的多步模拟、存读档与捕获。不能用八帧推算稳定帧率或跨轮优化幅度。CachyOS + GTX 1050 Ti 4 GB、窗口键鼠实机手感和长时运行均未验证 |

此表记录重建前的图片，原件保留在 `build/colab-cache/m1.fiLDiB/evidence/`。当前 `build/m1-previews/` 对应第 8 节。前轮发现的车轮侵入、门楣与车头共面和操作台取景问题已调整并重新捕获。

| PNG | tick | 帧耗时 ms | 视觉核查 |
|---|---:|---:|---|
| 01_residence_interior.png | 0 | 3743.390 | 住宅关闭的滑门、墙面、顶灯、柜体、地板与出行提示可见 |
| 02_bus_stop_arrival.png | 356 | 206.681 | B1 WORKS 牌清晰，车轮贴路，前门开启，站台在开门侧 |
| 03_bus_interior_window_view.png | 1192 | 293.077 | 14.7 km/h 入座存档恢复，扶手、座椅和窗外路口、树木可见 |
| 04_industrial_park_arrival.png | 4757 | 236.327 | 已下车，M01 员工门、坡道与独立货门可区分 |
| 05_workshop_interior_workstation.png | 4977 | 279.676 | 顶梁、照明、货架、工作站、示教器、护栏可见，领单时库存 12，钱包 0 |
| 06_robot_6axis_cycle.png | 5379 | 298.955 | 第 386 步，腕部、夹持件、夹具和护栏可辨。HUD 显示偏置 90 μm、在制 1、工资 0 |
| 07_inspection_rework_and_payout_hud.png | 7181 | 332.917 | 返工 1 次，合格 1 批，XP 10，原料 11，成品 1，钱包 150.00，回执 1 笔 |
| 08_return_bus_home.png | 19157 | 284.521 | 回到住宅内，从已开启的家门看见站牌和返程公交，HUD 确认往返完成 |

### 7.5　当前能力计数与余项

沿用第 5 节去重口径，职业新增登记 BusDriver，只有 IndustrialRobotOperator 能接单。交通前三种为步行、已有小汽车、公交，轨道仅登记。最后一列限本工业路线验收，因此只计步行和公交。

| 范围 | 已登记 | 已实现生成 | 已进入运行时 | 可进入 | 可交互 | 可完成任务 | 已通过测试 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 建筑 | 2 | 2 | 2 | 2 | 2 | 2 | 2 |
| 行业 | 1 | 1 | 1 | 1 | 1 | 1 | 1 |
| 职业 | 2 | 1 | 1 | 1 | 1 | 1 | 1 |
| 交通方式 | 4 | 3 | 3 | 3 | 3 | 3 | 2 |

当前验收限一个固定制造业测区、一车两站、一条加工线和按批结算。车辆扫掠与角色碰撞采用采样近似。缺料、满仓、停厂和长时空转由领域测试覆盖，图形回放覆盖水电排、货运、设备故障、人员闯入、拒收和恢复。没有单独的睡眠、时间加速或跨页卸载玩法验证。下一阶段需扩展建筑与场址生成，保留本路线和七个恢复检查点作为回归，并继续单独追踪三项 M0 失败。

## 8　M1 视觉重建（2026-12-18）

### 8.1　场址与兼容性

**首次运行请使用第 7.1 节的新槽 `build/industrial-b1.world`。** 公交车身从 5.30 × 2.08 m 改为 8.40 × 2.45 m，含车顶设备约 3.14 m。站台、候车亭和进站步道也需要更多净空。重新筛选生成数据后，布局仍为 `6840592562488491575`，住宅改为 `12237181344709513645`，投运 Plant 为 `11304691825440652299`，厂房为 `15430293331859952009`，B1 线路为 `6716574341965420188`。去程 347.675 m，返程 203.610 m。

`OMG-WORLD-3` 字节格式、结算代码、工单与物料状态机均未修改。第 7.2 节旧工业槽绑定另一组场址和路线 ID，`game/industrial/commute.cpp:38` 会拒绝恢复，未提供跨场址迁移。保留旧文件供旧版本使用。普通世界 v1/v2 迁移、本版工业档中途恢复及同槽别名重启均已复测。

### 8.2　参考与实现

开工前对照 `build/reference-sheets/m1/bus_and_shelter_ref.jpg`、`workshop_interior_ref.jpg`，检查 `game/xiangzhou/car.cpp` 与渲染器材质契约。使用实际运行时网格、绘制材质与局部光源。两张参考图仅用于目检。以下文件位于 `game/industrial/`，另列完整路径的文件除外。

| 范围 | 实际变动 |
|---|---|
| 材质和曲面 | `models.hpp`、`surfaces.cpp:51,112,177,325` 与 `CMakeLists.txt`。按材质分网格，曲面差分求法线与切线，增加圆角、弯管和分层涂装。轮胎、混凝土、压型钢板、环氧地坪、织物、木纹等生成 512² 颜色、法线和 ORM 贴图。车漆和深色玻璃带使用标签 9/10。站牌和屏幕以字体栅格化生成纹理，背光按像素调制。场景牌面取消立体点阵字 |
| 公交与人车关系 | `coach.cpp:10,43,77,150,217,266`、`view.cpp:39`、`commute.cpp:117`、`engine/transport/bus.hpp:14,48`、`bus.cpp:43,150`。弧面前围、风挡与胶条、雨刷、投射灯、镜臂、轮拱、轮毂、双侧内折门、空调舱、驾驶区、曲面座椅、封闭轮罩、扶杆吊环和防滑地面。车身包围盒、轮轴、门位与座位共用尺寸。进出站平滑变道，双向逐样本每侧测 13 点，按三点外接圆检查中心线半径。设计下限 5.4 m，实测最小 6.1924 m。后视镜及局部饰件未逐三角形参与碰撞 |
| 候车与建筑 | `rooms.cpp:62,113,147,188,264`、`engine/architecture/workshop.cpp:16`。钢架玻璃雨棚、风挡、金属条座椅、扶手和垃圾桶。站牌依据两段线路采样及无阻挡班车步进绘制地图和前六次关门时刻。住宅门扇收进墙内，边柜后移，门外铺砖。厂房采用 1.8 m 混凝土墙裙、竖向压型板、高窗、雨棚、玻璃人员门和分段货门，分隔货运地坪和绿色人行道 |
| 车间 | `hall.cpp:4,74,141,161,194`。钢柱、桁架、吊灯、桥吊、风管、桥架、配电柜、蓝橙货架、托盘与箱料。接近时安全门滑开，越过安全线仍停机。夹具台有槽板、定位销、夹钳、歧管及气管。桥吊、货门及建筑设备仍为场景构件 |
| 机台与状态 | `machines.cpp:14,70,102`、`view.cpp`、`hud.cpp`、`replay.cpp`。连杆、伺服壳、线束和夹爪跟随六轴变换。主屏六条读数取实际关节角，曲线由示教程序的 TCP 高度采样。运行亮绿灯，待机或暂停亮黄灯，故障或拒收亮红灯。示教器及急停按钮为模型细节，操作仍走第 7.1 节的工位键盘命令 |
| 着色器 | `shaders/material/mesh.frag:840` 对背光材质使用纹理颜色，`shaders/material/home.frag:311` 按像素足迹积分网丝覆盖率并区分车窗内外侧透光。更正场景局部灯的类型，使标准材质参与舱内与车间照明 |

### 8.3　回放、复测和逐图检查

在本地完成各轮源码编辑后执行 `bash build/colab-cache/run_m1_visual.sh quick`，沿用第 7.3 节自停机制和第 7.4 节回放参数。远端为 Colab CPU High-RAM，8 vCPU、54,750,392,320 B RAM、GCC 14、Release、Mesa llvmpipe LLVM 20.1.2、Vulkan 1.4.318。最后一次构建 208/208。脚本在退出时停止 omg-build，随后 `/root/.local/bin/colab sessions` 报告无活动会话。

| 最后一轮 CTest | 总数 | 通过 | 失败 | 跳过 |
|---|---:|---:|---:|---:|
| 第 7.3 节八个 M1 目标，含加强的 `tests/industrial.cpp:53` | 8 | 8 | 0 | 0 |
| texture.contract、planet.world_save、runtime.texture_pbr、runtime.shop、runtime.xiangzhou、runtime.settlement、runtime.planet_unified、runtime.planet_unified_m2 | 8 | 8 | 0 | 0 |
| 合计 | 16 | 16 | 0 | 0 |

共 233.84 s，其中 `runtime.industrial_commute` 用时 15.99 s。7 项 gpu 标签通过，Vulkan 核心及同步验证记录 0 错误、0 警告。未重跑 431 项全套，三项 M0 欠项仍按第 7.3 节跟踪。三轮证据依次保存在 `build/colab-cache/m1visual.nhfKjd/evidence/`、`m1visual.dmcbJD/evidence/`、`m1visual.aikDif/evidence/`，各轮均检查八张图。首轮发现护网远处断线、室内偏暗和钢板纹理方向错误。第二轮修正后复查，继续调整折门避免遮挡前轮，增加滑动安全门并改变抓取观察位置。最终工作树源码和本地 PNG 已与最后一轮上传包及回传证据逐字节核对。

最终八帧含初始化和跨帧模拟，平均 948.844 ms，首帧 4410.730 ms，峰值 RSS 1239016 KiB，设备本地分配峰值 198101128 B，每帧 115–249 次绘制。与初版相比，网格和纹理增加了内存与绘制开销。软件光栅化结果不能代替 GTX 1050 Ti 实测。

| 本地 `build/m1-previews/` | tick | 帧耗时 ms | 对照参考图和原问题的复看结果 |
|---|---:|---:|---|
| 01_residence_interior.png | 0 | 4410.730 | 住宅门闭合，木饰面与门框连续，门楣无原青色横纹 |
| 02_bus_stop_arrival.png | 290 | 453.359 | 线路牌、候车亭地图和时刻表可辨，折门打开，前轮和轮拱完整露出 |
| 03_bus_interior_window_view.png | 1274 | 450.936 | 入座存读档后起身走至后排，21.6 km/h，窗景、吊环、座椅及过道可见，未见轮胎露入车厢 |
| 04_industrial_park_arrival.png | 4828 | 457.379 | 高窗、竖肋、人员入口、装卸门及站牌同框 |
| 05_workshop_interior_workstation.png | 5010 | 417.415 | 从入口能看清屋架、风管、桥吊、护网、机台和两侧货架 |
| 06_robot_6axis_cycle.png | 5433 | 420.009 | 机器人第 358 步，夹爪持件，腕部、线束、基座和槽板可见 |
| 07_inspection_rework_and_payout_hud.png | 7263 | 478.384 | 屏幕与按钮分离，返工一次后合格一批、10 XP、15000 分、一笔回执 |
| 08_return_bus_home.png | 16291 | 477.912 | 已返家，门扇收起，边柜未穿门，可见铺装、站台和车轮 |

图片为运行时无头抓帧。八个视角未见明显门楣共面条纹或轮胎穿板。与照片相比，车漆环境反射、贴地阴影、材料老化和街区背景仍较简化。静帧不能排除其他角度或连续运动中的闪烁。没有新增可派工职业、交通种类或建筑类别，第 7.5 节计数不变。

## 9　M2 写实建筑与工业园生成（2026-12-18）

M0 与验收后的 M1 共同保存在本地 main 的一个检查点 `4c3c382a6cbc6738af6339f6d83d725c531764ab758cc8a049e24675c9110739`。M2 保留为工作区增量。下列结果取自该增量的 Release 构建。

### 9.1　如何玩第二份工作

任选一个入口。两者使用相同的测区与存档，住宅、班车、厂房和投运 Plant 的身份沿用第 8.1 节。

```sh
build/release/omg_runtime --planet --play --study industrial-city --world-save build/m2-city.world
build/release/omg_runtime --settlement study-industrial-city --play --world-save build/m2-city.world
```

1. 按第 7.1 节坐 B1 到 WORKS。M01 滑门后的机器人单仍为每批 100 件、基价 150.00 元。可以直接去总装，也可先完成 M01。切换前须交单或按 X 放弃未完工单。
2. 从 M01 门前沿绿色通道走到 GATE 01 玻璃门卫室，沿主通道过斑马线，进 A03 FINAL ASSEMBLY。靠近总装屏，按 Tab 选择 AutomotiveAssembler。回到 M01 可用 Tab 转回 IndustrialRobotOperator。
3. E 领单，R 选套件，E 预留，F 选同号套筒，E 锁定，E 开工。逐次按 E 紧固四个连接点，主屏依次点亮。四点完成后再按 E 提交验收。四次紧固合计一个模块，基价 100.00 元。J 暂停，F5 存档，F2 读档。锁定前按 O 注入 90 μm 偏差可测试拒收，返工校正后需重新紧固。
4. 验收即记账，可以立刻坐车回家。两种职业独立累计合格数、XP、等级和考试记录，使用同一个钱包。没有计时工资、待机收入或考勤要求。

### 9.2　生成、运行时与存档

| 层次 | 实现与取舍 |
|---|---|
| 体量与场址 | `engine/architecture/campus.{hpp,cpp}` 的 `generateCampus` 以真实投运厂房的局部坐标系定位两个街坊，保留中间道路。在现有测区上按种子变化入口、尺寸、高度、屋顶与维修间养护状态。检查投运、装卸、基底、道路、占地、高差和设备净距，失败通过 `Unbuilt` 报告原因 |
| 结构 | `Hall` 组合 `city::Building`、`FramePlan`、`city::Envelope`、`city::home::Plan`、`Services` 和设备清单。钢架跨度、柱截面、基础、办公楼板与楼梯核随用途生成。M01 复用原壳体和原有操作间 |
| 围护 | `game/industrial/campus.cpp` 生成女儿墙、双坡、锯齿采光、阶梯高跨四种屋面及高窗、门楣、雨水管、装卸门、缓冲件和屋面设备。区域 `StylePack` 设定香洲沿海、广州制造、旧工业区、现代园区的板材颜色、檐带、窗比、屋面、养护与植栽间隔 |
| 空间 | 先按设备占地、检修边距和高度求新厂房的尺寸下限，再围合房间。人员入口与货门分开。`Campus::clear/height/path` 与 `game/industrial/commute.cpp` 共用地坪、坡道、入口和障碍物。硬化地、停车位、门卫室、变配电围栏、物流门与货车回转区在同一坐标系。`game/industrial/view.cpp` 处理地表、移除硬化面内树木、补种边缘绿带 |
| 机电 | 钢桁架下的风管、线槽、灯具、桥吊、配电与消防设备按大厅生成。灯光读取供电状态。复用 `engine/settlement/industry.*` 的 Plant、供需和货运信息，整个测区共享 M1 产线库存，没有另算三套市政容量 |
| 设备、标识与老化 | `engine/industry/equipment.*` 定义 26 种设备及配套物的尺寸、端口、检修距，从产线和联锁区分 Stopped、Idle、Running、Starved、Paused、Fault、Maintenance。`game/industrial/{equipment,machines,surfaces,view}.cpp` 和 `models.hpp` 复用曲面、圆角、PBR 材质、字体纹理、六轴正运动学与香洲车模。Modern、New、Standard、Aged、WellMaintained、Neglected、Renovating、Inactive 分别给出窗下径流、墙脚溅污和货门轮迹参数 |

| 原型 | 建筑与可观察差异 |
|---|---|
| AutomotivePlant | M01 原操作间后方增加焊装单元。P02 高跨冲压与焊装有卷料、压机、传送辊、桥吊、护网与多机械臂。A03 配车身吊架、整车举升位、车轮及车门备料、检测架和总装工位。W04 有高架货位、托盘、周转箱与叉车。R05 是两层办公配套楼，含工位、更衣及用餐区。E06 维修间配置车床、机柜、空压机，室外另设变压器和配电围栏 |
| MachiningPlant | C07 的锯齿采光顶、带窗加工中心、冷却喷嘴、车床、输送与量检位，外部有棒料架 |
| ColdChain | F08 的浅色保温板、卫生罐、管路、包装带、封闭冷库门及室外冷凝设备 |

`engine/employment/tasks.*`、`engine/industry/line.*`、`game/industrial/{commute,hud,replay}.cpp` 使用工单所属职业和紧固进度。机器人按固定步推进，装配必须由输入推进。共用第 7 节的报价、返工、库存守恒与幂等结算键。`engine/persistence/{world_save.cpp,industrial_codec.hpp}` 保持 `OMG-WORLD-3`，写入 `industrial-city/2`，保留读取 `industrial-city/1` 的两份职业记录及原机器人任务语义。读档核对职业、阶段、紧固数、报价、合格数、库存和回执。旧程序无法读取新增子记录。

### 9.3　复测与证据

本地准备好源码后运行 `bash build/colab-cache/run_m2_burst.sh full`。脚本给 omg-build 设置 EXIT 自停。Colab CPU High-RAM 的 8 vCPU、54,750,392,320 B 内存、GCC 14、SDL3 dummy、Mesa llvmpipe（LLVM 20.1.2，Vulkan 1.4.318）完成 400/400 构建步骤。退出后 `/root/.local/bin/colab sessions` 回报无活动会话。

```sh
cmake --preset release -DCMAKE_CXX_COMPILER=g++-14 -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset release -j 8 -- -k 0
ctest --preset release --no-tests=error -j 8 --output-on-failure --output-junit /content/my-game/evidence/ctest.xml
```

`CMakeLists.txt` 注册 `tests/campus.cpp` 的五个 CPU 目标和 `tests/campus_walk.py` 的一个离屏目标。预检 15/15，耗时 57.80 s，未重复计入全量。全量用时 1431.74 s，20 项 gpu 标签全部通过。两条工业回放开启 Vulkan 核心及同步验证，日志检出 0 错误、0 警告。GCC 在原有商铺 `furnishStore` 排序代码上报数组边界警告，未修改该模块。

| 全量分组 | 通过 | 失败 | 跳过 | 证据 |
|---|---:|---:|---:|---|
| M2 | 6 | 0 | 0 | architecture.campus_generation、architecture.invariants_128seeds、architecture.weathering_styles、industry.equipment_library、employment.multi_occupation、runtime.m2_campus_walk |
| M1 | 8 | 0 | 0 | 第 7.3 节的八个原目标，含 runtime.industrial_commute |
| M0 其余原目标 | 420 | 3 | 0 | 对比 M0 和 M1 的 JUnit，未缺少旧用例，三项失败名称一致 |
| 合计 | 434 | 3 | 0 | 共 437 项，CTest 因三项原有失败返回非零 |

三项分别为 `CityMorphology.FrontagesKeepFullConflictAndSightEnvelopeClear`、`HomeSession.StreetAndExposedSoilBothReachTheHillsideDoor`、`HomeSession.CrossTheOpenDoorAndWalkAroundTheShelfToAWindow`。

- 同一制造业测区上使用 0–127 共 128 个园区种子。另一份独立快照反转建筑、工厂与道路边顺序，在异步线程重建。128/128 方案一致，产生 128 组不同尺寸组合。核对楼间隔离、设备与墙面及相互间检修距、绿带避让，按不大于 7.7 cm 的步长检查 1024 条站点至室内目标路径。货车以 6 × 2.38 m 车身采样，128 次经半径 6 m 回转后倒向 W04 的检查通过。生成测试另覆盖未投运、缺装卸位和基底尺寸不符。
- 双职业测试回家读档后空转 216000 步，仍为两笔工资。继续装配至 20 个合格模块，钱包 215000 分，装配 Lv.2、200 XP，机器人操作仍为 Lv.1。重复提交不增薪。
- 本地证据在 `build/colab-cache/m2.MlGkgc/evidence/`，含 preflight.xml、ctest.xml、LastTest.log、validation.log、两套回放日志、profile.csv 和 PNG。对照目录为 `m0.GKbdAg`、`m1.cCLbAM`。已逐字节核对上传包中的 664 个文件和回传的八张 M2 图片。

### 9.4　图形回放与逐帧检查

回放使用独立新槽。第一帧以高位观察相机看园区，角色仍在厂站。步行、进门、工作、存读档与返程通过同一套操作指令完成。沿途进入 R05 和 E06 首层，A03 紧固两点后保存再读档，返程前再次读档。测试另用 settlement 入口重启同一世界。

```sh
build/release/omg_runtime --planet --play --study industrial-city --campus-replay \
  --headless --validation --frames 8 --size 1280x720 --capture-sequence build/campus-seq \
  --profile build/campus.csv --world-save build/m2-replay.world
```

| 本地 build/m2-previews/（1280×720） | tick | frame_ms | 逐图复核 |
|---|---:|---:|---|
| 01_campus_overview.png | 4828 | 4412.060 | 两个街坊、中间道路、斑马线、绿色步道、停车区、货门与回转线。高处雾化较强 |
| 02_automotive_campus_entrance.png | 5369 | 438.867 | 玻璃门岗、读卡器、员工门和主标识清楚。前景栏杆遮住部分副牌 |
| 03_stamping_and_welding_hall.png | 11504 | 642.909 | 钢卷与压机、右侧机械臂、车身、护网、桥吊和风管同框。M01 返工后已入账 15000 分 |
| 04_final_assembly_hall.png | 13167 | 599.896 | 举升和吊挂车位可见。A03 实体屏四点完成，HUD 显示本单 100.00、累计 250.00、两笔回执 |
| 05_highbay_warehouse_forklift.png | 14389 | 548.065 | 货架、托盘和叉车分离，门架和两支货叉可辨 |
| 06_machining_plant_cnc.png | 15663 | 643.799 | 锯齿采光、旧厂板材、加工中心滑门、主轴及冷却喷嘴可见 |
| 07_food_coldchain_and_aging.png | 16787 | 491.668 | 与 06 对照，浅色保温板、罐体、管路、冷库门和包装带可辨。老化对比跨两帧 |
| 08_m1_commute_regression.png | 24250 | 560.874 | 住宅内回望 B1，门框、站台、车轮可见，往返完成。M01 内外景另见同轮 evidence 下 04–07 |

最终两个回放的 16 张图均已查看。迭代中调整了叉车检修净距、相机距离、总装车位附近构件、冷库标识及总装屏。最终静帧未见明显穿墙、悬空、门楣共面条纹或黑屏。静帧无法证明任意视角及连续运动中均无闪烁。

| 全量轮离屏回放 | CTest 秒 | 日志 mean_wall_ms | CSV 帧中位 ms | 峰值 RSS KiB | 设备本地峰值 B | 每帧绘制 |
|---|---:|---:|---:|---:|---:|---:|
| runtime.m2_campus_walk | 17.12 | 1044.592 | 580.385 | 1407912 | 255428416 | 232–609 |
| runtime.industrial_commute | 17.48 | 1053.278 | 598.030 | 1457108 | 252806976 | 115–641 |

八帧含首次上传和跨帧模拟。园区 CSV 的 frame_ms 均值 1042.267 ms，离屏初始化 1602.71 ms。软件光栅与短回放不能推断 GTX 1050 Ti 4 GB 的实时帧率，新增建筑和设备提高了内存及绘制开销。

### 9.5　能力计数与范围

| 范围 | 已登记 | 已实现生成 | 已进入运行时 | 可进入 | 可交互 | 可完成任务 | 已通过测试 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 建筑 | 9 | 9 | 9 | 9 | 3 | 3 | 3 |
| 行业 | 3 | 3 | 3 | 3 | 1 | 1 | 1 |
| 职业 | 3 | 2 | 2 | 2 | 2 | 2 | 2 |
| 交通方式 | 4 | 3 | 3 | 3 | 3 | 3 | 2 |

沿用第 7.5 节的端到端任务口径。住宅加八座园区建筑均已步行进出，交互和任务验证只计住宅、M01、A03。M01 归入汽车制造，同一行业的两种工单只计一个行业。机械加工、冷链已有可进入场景，尚无独立派工。司机只登记。叉车模型不计为可驾驶交通工具。

**边界**　128 个种子变化的是同一测区的园区方案，未覆盖 128 个不同城市。检查基于设计包围体、采样路径和静态净距，未验证每个设备端口的可达性、动态货车调度或逐三角形碰撞。叉车、桥吊、冷库与多数辅助设备用于展示。叉车和检修空间依靠标线与净距预留。办公楼二层及楼梯有几何，当前可步行范围限首层。场地仍在工业 study 内，未扩展为跨区流送的工业城市。

## 10　M3 行星地质、自然洞穴、人工矿井与地下科研设施（2026-12-18）

已验收的 M2 保存在 main 本地提交 `555120b2fd8887852cc914a6744258e2ee54ce576a644f8da2e3b552e11026ea`，未推送。以下记录是其上的 M3 工作区增量。

### 10.1　进入与计件操作

```sh
build/release/omg_runtime --planet --play --study industrial-city --world-save build/m3-city.world
build/release/omg_runtime --settlement study-industrial-city --play --world-save build/m3-city.world
```

- 按第 7.1 节乘 B1 到 WORKS，沿门岗绿道进入第 9 节园区主通道，向西过街。沿调查区道路依次可到 R01 科研楼、FE1 铁矿、喀斯特溶洞、地下河和玄武岩裂隙。三个自然洞口与矿井独立。场景内 WASD 行走，方向键或左键拖动转头，F5 保存，F2 恢复，Enter 查回执。
- **矿工**　沿钢拱斜巷走到 FACE 距离接近 0 的位置，Tab 选 Miner。依次按 E 领单、采出、装车。采出即扣减 1 吨，运回地面时沿轨道走到 SCALE 提示约 0 m，按 E 称重，再按 E 提交。每合格车基价 120.00 元。离开、重进和读档不会刷新矿量，放弃已采出的批次不回填矿床。
- **研究员**　从玻璃门厅进入电梯，按左方括号上行一层，右方括号下行一层。到 B4 后去电梯外右侧 AX17 屏，Tab 选 LabResearcher。用 E 领单、核样、锁定校准、运行扫描、生成报告及提交。想验证拒收时在锁定前按 O 加 90 偏差，提交后收入仍为零。按 O 归零再锁定、扫描、生成并提交，基价 800.00 元。六个虚构通道以 1000 为参考，最大绝对误差不得超过 50。屏幕曲线是示意，验收与 HUD 峰值采用同一计算。
- 活动工单结束或在对应区域按 X 放弃后才可换职。报价、技能倍率、等级、经验、考试、验收单元与幂等键沿用第 4、7、9 节。每车或每份报告各计一个验收单元，等待、乘车、升降、返工次数均不产生工资。

### 10.2　模块与实际边界

| 文件 | 本轮实现 |
|---|---|
| `engine/geology/{geology,strata,groundwater,deposits}.{hpp,cpp}` | 从行星定义、测区候选点切平面和厂房局部轴构造勘测坐标。按行星空间连续采样褶皱、断裂、火山、岩溶、盆地和水位，利用岩层厚度、走向、成矿带与富集区生成矿体。每个矿体有稳定 ID、属区、类别、三维中心、方向、半轴、吨位和品位，按累计采出量计算剩余与开采状态 |
| `engine/underground/occupancy.*`、`engine/architecture/research.*` | 按优先级先登记已有园区基础、管线、科研楼各层与电梯连接面，再预留各洞体和矿井。AABB 初筛后计算盒体和线段扫掠球体的距离。共享界面要求双方端口与允许用途匹配。可按指定顺序尝试侧移、改深度、整体换位，冲突无解返回 Occupied。缺路、无矿由选址器区分。类型覆盖地下商铺、停车、地铁、公铁隧道等，后续交通生成器尚未逐一接入 |
| `engine/underground/{cave,volume}.*` | 主通道、侧支、盲竖井与变宽洞室构成骨架。与山体进行平滑布尔减法，采用 `engine/hillside/r2/sdf_dc` 的共享格点、Hermite 采样、QEF 和双重轮廓提取。四个局部体积各 2×3×2 块，每块 32³ 单元，间距 0.5 m。场地按需构造并缓存，进入西区时集中准备模型。脚下采用相同三角网的分带求交，另查人体净空、岸线、较大碎石、柱体与石笋 |
| `engine/underground/mine.*`、`game/industrial/underground.cpp` | 在西侧道路接入条件下，比较铁矿透镜体品位、标高与行星地形高差，选取斜巷。地面含井架、风机房、办公更衣间、配电、堆料及破碎料斗。井下含钢拱、灯具、管线、排水、轨道、矿车、检修点和采面。采用步行牵引矿车的斜巷方案，地表井架为模型 |
| `engine/underground/laboratory.*`、`game/industrial/research.cpp` | L1 接待与会议、L2 材料测试、L3 办公。B1 停车与物流隔断、B2 测试工位与机械臂、B3 11 m 高实验厅与观察廊、B4 机柜和封闭冷通道、B5 泵组与配电。楼面相对门厅依次为 −4.4、−8.8、−19.8、−24.2、−28.6 m。地上楼梯可行走，轿厢按固定步移动，运行时锁定出入口 |
| `game/industrial/{models.hpp,surfaces.cpp,view.cpp}`、`shaders/material/mesh.frag` | 程序化岩材颜色、法线及 ORM，三向投影、湿岩与起伏水面、金属、玻璃和文本纹理。洞口纵深 3–13 m 平滑衰减日光，电梯按下行深度衰减，深部关闭太阳直射与天空环境项，采用局部光和室内漫反射。区域分配灯光，避免挤占 16 灯上限 |
| `engine/employment/tasks.hpp`、`engine/industry/line.cpp`、`game/industrial/{field.cpp,commute.*,hud.cpp}` | 复用原报价、任务、钱包与回执，矿石和报告独立于厂内零件库存。两种新职业使用索引 3、4，旧职业索引保持不变。回放经相同的移动与交互输入执行 |
| `engine/persistence/{industrial_state.hpp,industrial_codec.hpp,world_save.cpp}` | 保持 OMG-WORLD-3 外层、校验、代次和 .prev，工业子记录升为 industrial-city/3，保存矿床扣减表、电梯当前层、目标层、高度、偏差状态、五个职业槽和工单。保留 /1、/2 的读取。回放入口在 `game/runtime/{main.cpp,runtime.hpp}` |
| `CMakeLists.txt`、`tests/{underground.cpp,underground_walk.py,campus_walk.py}` | 注册五项 M3 CTest，更新园区重启测试的当前子记录标记。既有 M1/M2 回放仍单独运行 |

资源目录共 17 类，含铁、铜、铝土、煤、原油、天然气、金、银、锂、镍、稀土、石灰岩、石英、黏土、盐、磷矿和铀。当前实机开采工单只接铁矿。矿床测试覆盖全部类别的生成和差量持久化。

### 10.3　复现与测试证据

每轮在本地编辑后才按需启动 Colab CPU High-RAM，8 vCPU、54,750,392,320 B RAM、GCC 14.2、SDL dummy、Mesa llvmpipe LLVM 20.1.2、Vulkan 1.4.318。脚本 `build/colab-cache/run_m3_burst.sh` 使用 EXIT 陷阱停止 omg-build。最终 `/root/.local/bin/colab sessions` 返回无活动会话。

```sh
bash build/colab-cache/run_m3_burst.sh full
bash build/colab-cache/run_m3_burst.sh quick
# 远端全量构建与测试
cmake --preset release -DCMAKE_CXX_COMPILER=g++-14 -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset release -j 8 -- -k 0
ctest --preset release --no-tests=error -j 8 --output-on-failure --output-junit /content/my-game/evidence/ctest.xml
# 手动复现八帧回放须用无主文件与 .prev 的新槽
build/release/omg_runtime --planet --play --study industrial-city --underground-replay \
  --headless --validation --frames 8 --size 1280x720 --capture-sequence build/m3-seq \
  --profile build/m3.csv --world-save build/m3-replay.world
```

| 轮次 | 通过 | 失败 | 跳过 | 说明 |
|---|---:|---:|---:|---|
| 全量前预检 | 20 | 0 | 0 | 128.02 s，不重复计入全量 |
| 全量 M3 | 5 | 0 | 0 | 4 项 CPU 加 1 项图形 |
| 全量 M2、M1 | 14 | 0 | 0 | 原 6 项与 8 项 |
| 全量 M0 目标 | 420 | 3 | 0 | 三项名称见第 9.3 节 |
| 全量合计 | 439 | 3 | 0 | 415/415 构建步骤，442 项，2539.90 s，21/21 图形通过。与 M2 JUnit 比较没有丢失用例或新增失败 |
| 最后调整后专项复测 | 21 | 0 | 0 | 229/229 构建步骤，141.12 s。覆盖 M1–M3 全部 19 项、planet.world_save、texture.contract。三条工业图形回放通过 |

全量轮为 `build/colab-cache/m3.IpjlKd/evidence/`。随后优化矿区办公更衣间、称重定位、B3 视角、逐层出梯及轿厢运行中恢复验证，消除本轮代码的变量遮蔽警告。最终专项证据为 `build/colab-cache/m3.noChFB/evidence/`，未再重跑另外 421 项。两轮 validation.log 均为 0 字节，核心与同步验证检出 0 错误、0 警告。原有商铺编译警告仍在。最终上传包 689 个文件与工作区一致，八张本地 PNG 与回传原件逐字节一致。

| 新目标 | 最终耗时 | 实测内容 |
|---|---:|---|
| geology.deposits_128seeds | 4.96 s | 74821–74948 共 128/128 个行星种子，同一采样区共 5560 个矿体，17 类均出现。检查重建、ID、品位连续性、富集与空区、超采拒绝，每种子独立存读扣减表 |
| underground.occupancy_conflicts | 0.01 s | 基础与斜向隧道实际碰撞、包围盒相交而实体分离、深度调整和无解。实机场地另检查楼板相接的电梯端口 |
| underground.caves_and_dc_seams | 12.33 s | 四个诊断体积加四个实机场景体积，逐边恰有两个相邻三角形，单位法线，反序输入顶点相同，入口、中心步行线、外壁阻挡及深处日光系数为零。实机四体积闭合边数依次为 85050、85866、84132、77166 |
| underground.mine_and_lab_careers | 7.81 s | 采出扣量后存读、结薪、实验拒收重做、重复验收、空转 9000 步、四职业同档各一单合计 117000 分。构造旧 /1 和 /2 工业记录并重新校验迁移。世界 v1、v2 由 planet.world_save 回归 |
| runtime.m3_underground_walk | 35.57 s | 住宅乘 B1、三类自然洞穴、矿井及办公室、科研楼八层出梯、L1/L2 楼梯、B2 到 B3 运行中恢复、B4 返工与发薪、settlement 别名重启。另两项 runtime.industrial_commute 和 runtime.m2_campus_walk 分别为 58.17、30.91 s |

早期异常包括模型名称遮蔽、局部岩壁折叠造成四面共边、灯光容量超限与岩纹拉伸。先在本机单进程小型网格诊断中定位异常边，再调整体积场细节频率、纹理投影和光源提交范围。完整构建、CTest 和 Vulkan 抓图均在 Colab 执行。

### 10.4　最终图像与性能

| 本地 build/m3-previews/，1280×720 | tick | frame_ms | 复查 |
|---|---:|---:|---|
| 01_karst_cave_interior.png | 10597 | 9406.050 | 拱顶、钟乳石、石笋和碎石可辨，左右照明有冷暖差别 |
| 02_underground_river_lake_cave.png | 12599 | 2924.370 | 湿岩岸线与蓝绿色水面连续，水面可见局部反光 |
| 03_lava_fissure_cave.png | 14601 | 661.903 | 倾斜玄武岩柱和裂隙通道，深色顶壁仍保留细节 |
| 04_mine_surface_portal_and_hoist.png | 18089 | 891.905 | 井架绳轮、风机、支撑管线、料斗、矿堆、办公室与斜巷入口。井架部分遮挡门楣字牌 |
| 05_mine_underground_drift_and_work.png | 19124 | 676.248 | 装矿车、钢拱、工作灯与采面，余量 6358 → 6357 吨，交付前工资为零 |
| 06_research_campus_exterior_and_lobby.png | 21315 | 652.159 | 玻璃幕墙、雨棚、楼梯、接待区，交车后余额 12000 分 |
| 07_underground_lab_b3_experiment_hall.png | 25128 | 716.336 | 高跨梁、试验装置、观察廊、仪表与管线 |
| 08_underground_lab_b4_datacenter_and_payout.png | 26026 | 829.841 | 机柜、冷通道、报告通过，峰值误差 9、上限 50，本单 800.00，余额 920.00，两笔回执 |

逐张检查全量轮八帧，最终轮 04、07 已重新查看，其余六帧与全量轮原图完全相同。所查画面未见明显天空穿透、岩面裂缝、黑屏或悬空管线。静帧与选定体积的拓扑检查不能证明任意视角、任意种子都没有交叠或闪烁。

最终八帧 mean_wall_ms 为 2098.010，CSV 帧均值 2094.851 ms、中位数 773.089 ms，离屏初始化 3457.27 ms，峰值 RSS 1177000 KiB，设备本地分配峰值 180415188 B，绘制 10–156 次。首帧包含资源准备和跨帧模拟。软件光栅数据不能替代 GTX 1050 Ti 4 GB 实机评测。

### 10.5　能力计数与局限

| 范围 | 已登记 | 已实现生成 | 已进入运行时 | 可进入 | 可交互 | 可完成任务 | 已通过测试 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 建筑 | 11 | 11 | 11 | 11 | 5 | 5 | 5 |
| 行业 | 5 | 5 | 5 | 5 | 3 | 3 | 3 |
| 职业 | 5 | 4 | 4 | 4 | 4 | 4 | 4 |
| 交通方式 | 4 | 3 | 3 | 3 | 3 | 3 | 2 |

沿用第 9.5 节任务验收口径。铁矿和科研楼各计一个设施，洞穴单列 3/3 可进，楼层、办公室和井架不重复计数。行业新增采矿和科研。司机仍无独立计件任务。矿车与电梯是场内设备，不计为公共交通方式。

- 目前使用单一工业测区，矿带、洞形、储量由勘测数据和种子决定，入口沿固定场地走廊配置。128 种子只验证矿床，未对 128 个不同城市做地下空间布置验证。其余资源尚无开采工单。占用索引提供冲突检测和候选移位，尚无全行星跨区隧道自动寻路。
- 斜巷运输跟随步行位置，水面、井架、试验装置与多数机电设备采用视觉模型。未模拟自由矿车动力学、实时地下水流、岩体塌陷或真实实验。碰撞以体积面、净空和设施区域近似，支洞、检修设备、观察廊及封闭机柜区域未逐一做可达性验收。

## 11　M2、M3 重点模型重建与复核（2026-12-18）

### 11.1　范围与依据

在 `main` 本地提交 `78c20764a056696818f27a5e1273eb9987fecc4589c3d9d9f59ff9a0a050bed5` 保留 M3 逻辑。以下画面改造留在工作区。第 9、10 节的旧实拍和性能记录仍可用于比较。沿用第 10.5 节能力计数，机械细节和陈列物不增加可操作职业或任务数。

先用内置图像生成工具制作四张参照图，原图及同名提示词保存在 `build/reference-sheets/m2-m3/`。这些图仅用于观察轮廓、部件比例和材质。实拍取自渲染器输出的 1280×720 帧，按原尺寸从 PPM 无损转为 PNG。

| 参考图 | 实拍目录和编号 | 实现 |
|---|---|---|
| `industrial_machines_ref.png` | `build/m2-previews/` 03、05、06、07 | `game/industrial/equipment.cpp` 重建四柱压机、双槽门架叉车、带刀库和冷却嘴的加工中心、带封头及快装管件的夹套罐。`campus.cpp` 按固定设备位置将接触遮蔽写入地坪顶点。 |
| `caves_geology_ref.png` | `build/m3-previews/` 01、03 | `game/industrial/underground.cpp` 生成 48 段主滴石、28 段帘边滴石、流石褶皱、破裂岩片、六边柱体的倒角和横向冷却节理。沿用原有 SDF、双轮廓网格与通行判定。 |
| `mine_surface_and_drift_ref.png` | 同目录 04、05 | 岩坡与翼墙、井架斜撑及双绳轮、卷扬房、肋板料斗和斜皮带、带网罩双风机、工字钢拱架、拼接板、法兰风管、铆接 V 形矿车与碎矿。 |
| `research_lab_and_b3_ref.png` | 同目录 06、07 | `game/industrial/research.cpp` 增加层间带、遮阳百叶、接待区、办公家具、试样柜、屋面机房与广场。B3 装置包含曲面封头、玻璃观察窗、拉杆、螺栓圈、仪表阀组、编织软管、栈桥与仪器架。 |

`fabrication.hpp/.cpp` 提供共用曲面、法兰、阀门、梯栏、仪表和管路生成器。`models.hpp`、`surfaces.cpp` 共享拉丝钢、氧化层、烤漆、方解石、玄武岩及矿石六套 1024² 纹理，每套含 sRGB 反照率、线性法线及 ORM。加工中心的坐标与刀具画面使用 1024×576 字体纹理，表示静态仪表布局。`shaders/material/mesh.frag` 的标签 24 用与视线、粗糙度和切线相关的解析反射带近似车间环境，未做实时场景反射。

`engine/architecture/research.cpp` 为花池与路桩增加行人避让范围。`replay.cpp`、`field.cpp` 调整实走停点和朝向，使压机模具、叉车驾驶舱、矿车车轮及 B3 右侧仪器架可见。部分前后画面的机位不同。未改计件、职业状态机、矿床扣减、存档格式与原测试断言。新增线缆、岩屑和紧固件采用所属设施或地质体的粗粒度碰撞。

### 11.2　几何量与开销

用同一个串行计数程序分别调用检查点与更新后的建模函数，按各层最终索引数除以 3 求和。最后两列为独立材质分组数。矿车不含另绘制的矿石，矿场统计 `yard`，首层统计 `storey(0)`，实验区包含行车和仪器架。

| 单件或分区 | 原三角形 | 新三角形 | 原分组 | 新分组 |
|---|---:|---:|---:|---:|
| 液压机 | 6,976 | 84,244 | 6 | 11 |
| 叉车 | 6,290 | 60,796 | 6 | 10 |
| 加工中心 | 5,282 | 30,868 | 7 | 12 |
| 食品罐 | 3,646 | 59,300 | 4 | 5 |
| 矿场地表 | 27,154 | 135,330 | 9 | 13 |
| 矿车 | 1,692 | 26,428 | 2 | 4 |
| 科研楼首层 | 14,948 | 36,646 | 11 | 13 |
| B3 实验区 | 22,052 | 206,292 | 8 | 12 |

末轮为 Colab CPU High-RAM，8 vCPU、50 GiB，Mesa Vulkan llvmpipe（LLVM 20.1.2，256 bits）。每条路线采 8 帧，首帧含资源准备和推进模拟。下表数字来自末轮日志与 CSV。软件光栅结果不能外推至 GTX 1050 Ti 4 GB。额外几何、贴图与资源驻留有实际内存成本。

| 路线 | mean_wall_ms | frame_ms 中位数 | 设备本地分配峰值 B | 进程峰值 RSS KiB |
|---|---:|---:|---:|---:|
| M2 园区 | 1067.889 | 622.336 | 316806480 | 1510604 |
| M3 地下 | 1493.890 | 513.941 | 330114076 | 1849512 |

### 11.3　验证范围

使用 `build/colab-cache/run_visual_burst.sh`，由 EXIT 陷阱关闭 `omg-build`。配置为 `cmake --preset release -DCMAKE_CXX_COMPILER=g++-14 -DOMG_GRAPHICS_TESTS=ON`，按目标构建 `cmake --build --preset release -j 8`，实机回放使用 `--headless --validation --size 1280x720`。以下证据相对 `build/colab-cache/`。

| 轮次 | 通过 / 总数 | 失败 | 跳过 | 证据与处理 |
|---|---:|---:|---:|---|
| 首轮重建 | 21/21 | 0 | 0 | `visual.ggeclj/evidence/ctest.xml`。检查后改正立面遮字、金属竖白线和洞穴重复构型。 |
| 图形回归 | 39/39 | 0 | 0 | `visual.ebeJJJ/evidence/{ctest,graphics}.xml`。21 项用时 90.34 s，排除三条已测通勤回放后的 18 个 gpu 目标用时 990.25 s。图形共 21/21。 |
| 工业场景细化 | 20/21 | 1 | 0 | `visual.MkJCCc/evidence/LastTest.log`。科研楼外景叠加窗边灯和室内灯，22 盏超过 16 盏上限，M3 回放显式失败。 |
| 修正后复测 | 21/21 | 0 | 0 | `visual.HGdJMm/evidence/ctest.xml`。广场视角提交 9 盏，室内使用所在楼层和电梯共 13 盏。保留容量检查。耗时 90.41 s，其中三条图形回放 79.41 s。 |

末轮含 M1 8/8、M2 6/6、M3 5/5、`planet.world_save` 和 `texture.contract`。三条回放分别为 34.83、18.53、26.05 s。矿量从 6358 降至 6357，交车 12000 分，B4 报告结算后 92000 分、2 笔回执。图形轮与末轮 Vulkan 验证错误、警告均为 0。图形轮后仅细化工业测区，公共着色器相同，未重复其余 18 项，也未重新跑全仓 442 项。GCC 14 对原有 `game/shop/store.cpp` 有数组边界警告。末轮后仅将试样局部变量 `h` 更名为 `sampleHeight` 消除遮蔽警告，单文件 `-Wshadow -fsyntax-only` 通过。

### 11.4　逐帧对照

逐张查看末轮 M2、M3 各 8 帧，对其中 10 帧与参考图作独立复评。构图看主体辨识、遮挡、透视，照明看层次、接触与高光，材质看肌理和反射，各占 3 分。可辨的功能细节占 1 分。各项步长 0.5。平均分从 5.15 增至 7.60，属于主观复核。可见三角形为 `view.cpp` 按可见绘制项和实例数估算的整帧提交量，未扣除深度遮挡。文件编号从 01 开始，对应日志的 frame=0。

| 画面 | 原总分 | 构图 | 照明 | 材质 | 细节 | 新总分 | 可见三角形 | frame_ms | 检查结果与余项 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| M2 03 压机 | 5 | 2.5 | 2 | 2 | 1 | 7.5 | 922440 | 672.738 | 钢卷让出导柱和模具，顶缸露出较少，底座阴影偏淡。 |
| M2 05 叉车 | 5 | 2.5 | 2 | 2 | 1 | 7.5 | 840360 | 572.722 | 门架链条、驾驶位和轮毂可见，黄漆偏哑，货叉投影弱。 |
| M2 06 加工中心 | 5.5 | 2.5 | 2 | 2 | 1 | 7.5 | 1156766 | 711.888 | 主轴、夹具、喷嘴和坐标屏可见，排屑器局部被挡，机壳偏干净。 |
| M2 07 食品罐 | 5 | 2.5 | 2 | 2.5 | 1 | 8 | 1075148 | 526.152 | 人孔、液位管和底阀清楚，后方管网较疏，右侧冷库牌部分出画。 |
| M3 01 喀斯特 | 6 | 2.5 | 2 | 2 | 1 | 7.5 | 1508848 | 7183.07 | 石柱湿润褶皱和岩屑可见，部分石帘根部衔接生硬，右前方偏亮。 |
| M3 03 玄武岩 | 5 | 2.5 | 2 | 2.5 | 1 | 8 | 523082 | 535.643 | 阶梯节理、氧化斑和落石可辨，通道仍偏直，远壁偏平。 |
| M3 04 矿场 | 4.5 | 2.5 | 1.5 | 2 | 1 | 7 | 2025214 | 756.700 | 配电柜移出风机前方，井架、料斗及斜带可辨。山坡占比偏小，从外看巷道远端仍偏亮。 |
| M3 05 斜巷 | 5.5 | 2.5 | 2 | 2 | 1 | 7.5 | 791894 | 433.142 | 轨轮、车钩、铆接斗、拱肋拼接板清楚，护板与枕木过于齐整。 |
| M3 06 科研楼 | 5 | 2.5 | 2 | 2 | 1 | 7.5 | 849514 | 425.836 | 主标牌无竖向遮挡，窗后可见暖光陈列。上层陈设重复，幕墙反射偏弱。 |
| M3 07 实验厅 | 5 | 2.5 | 2 | 2.5 | 1 | 8 | 903078 | 461.180 | 避开电梯井后可见仪器架、视窗及阀组，后壁偏亮，管线密度低于参考。 |

这些静帧中没有发现明显地形裂口或大面积穿插。运动中的闪烁、近距离小部件接缝和其它视角的光照仍需实机巡检。独立评分和软件渲染测试不能代替用户视觉验收。自停脚本结束后，`/root/.local/bin/colab sessions` 返回 `No active sessions found on server.`。

## 12　M4 能源、工业生产与供应链

M2、M3 画面验收后在 main 本地建立检查点 `7b48ad32d6585391cb834062f4c0e2c833713f35253cf721251828d9f03694d4`。M4 在工作区开发。下列入口使用独立的工业世界槽。两种交互入口可以相互续玩。回放从一个新槽启动。

```sh
build/release/omg_runtime --planet --play --study industrial-city --world-save build/industrial.world
build/release/omg_runtime --settlement study-industrial-city --play --world-save build/industrial.world
build/release/omg_runtime --planet --play --study industrial-city --world-save build/m4-new.world \
  --energy-replay --headless --validation --frames 8 --size 1280x720 \
  --capture-sequence build/m4-frames --profile build/m4-profile.csv
```

### 12.1　现场路线和计件规则

从住宅乘 B1 到厂区，沿 M3 西侧勘测道路走至测区 x = −216 的南侧入口。下表的坐标以入口为原点，换算见 `engine/architecture/power_site.hpp`。检查点交互半径 1.85 m。回放在 `game/industrial/energy.cpp` 使用与手动模式相同的行走、朝向和按键指令。

| 位置 | 操作和结果 |
|---|---|
| 升压站外侧 (7, 10) | Tab 选择电厂技术员，E 领单，再按 E 记录母线功率。 |
| 冷却区 (6, 23.8) | 从局部 x = 1.45 的检修通道向里走，E 记录冷却水流量。 |
| 汽轮机旁 (−9, 26) | 原路退至 y = 14.4，绕开回收管线，经 x = −7 的大门进入汽机房。E 采集机组出力。 |
| 控制台 (−5.9, 38.5) | 穿过 y = 34 的门。E 生成报告，再按 E 验收。可在两步之间按 G 演练降载，检查 M01 停工。通过后恢复机组，基价 250.00 元。 |
| 给水泵 P-04 (−5, 28) | V 产生轴承故障，Tab 选择机械维修员。依次按 E 领单、诊断、领件换件、试车、记录、验收。试车前按 O 可模拟复检失败，返工后再验收，单次基价 300.00 元。 |
| 货场入口与公交 | 到局部 x > 16 的货场查看交车数、钢材累计产量、现货、在途和派车数。沿勘测道路返回乘 B1，Enter 核对账本。 |

控制台 G、V 分别切换降载和停站，H、L 切换供水和排污，C 切换货运，左右方括号分别切换预处理和回收受阻，R 控制区域矿源，F 切换市场需求。J 暂停或继续，X 放弃当前工作，F5 保存，F2 重载。在制工单结清或放弃后可转岗。同一时刻一张个人工单，六个职业分别累计合格数、经验、等级和考试记录。司机仍只登记。接单冻结报价，结算键沿用玩家、实例和验收单元，失败、等待、停机、时间加速不发薪，返工不另开实例。停站不撤回历史收入。

### 12.2　电力、市政与物料

- `engine/energy/generation.*` 登记核电 1100 MW、燃煤 600、燃气 240、水电 320、风电 62、光伏 12、地热 55、生物质 24。各有场址条件、厂房与设备类别、输入资源强度、并网节点、负荷、出力和检修折减。测区实际部署燃气与光伏共址，光伏资源系数 0.75，燃气演练降载至 25%，此时可发 69 MW。其余六类当前只有机组模型与选址数据。
- `engine/energy/grid.*` 和 `distribution.*` 按发电、高压输电、变电馈线和用户结算有功平衡。区域基础负荷 76 MW 加聚落已供的非本厂负荷，交通 4 MW，工业用电随运行配方变化。保供顺序为市政、交通、工业。按 `Plant.id` 派生节点，核对现有 `Utilities` 的水、电、排水终端和楼栋。静态容量、污水处理量和捕集量来自已投运的 `Plant`。预处理与回收限制分别作用于处理量与捕集量。工业停机原因取并集，恢复一项不会抹掉其它故障。
- `engine/economy/{market,contracts,trade}.*`、`engine/industry/supply_chain.*` 维护 30 种商品、23 个配方、原料库存、仓容、能耗、水量份额和加工周期。每 120 个固定步推进一次。以含包装和副产物的吨当量批次核算。每种商品满足期初加进口加生产，等于可用、预留、在制、在途、待检、完工、已交付、废料及转入其它配方的消耗之和。配方总消耗等于总生产。发运时锁定商品价格、批量和唯一订单号，两次货运推进后入库。货运受阻期间保留在途余时。
- 启动时含铁矿 12、煤 12、钢 18、机械 6、备件 6。区域铁矿源和玩家有限矿床分别计量。玩家验收交车后进入待派队列，优先取得入库空间。煤、石灰石、原油、农产品、木材、电子元件由外部贸易口补充。泵故障且备件耗尽时通过同一贸易口发紧急订单，受阻时仍需等运输恢复。M01 补料成功才从区域钢材划出一批。维修从备件库存扣件。后台批次不会写入个人账本。
- `engine/employment/maintenance.*` 维护巡检记录、复检和返工。`engine/persistence/industrial_codec.hpp` 在 `OMG-WORLD-3` 中写入 `industrial-city/4`，保存读数、电网控制、库存、工序余时、货单、矿车、市场与职业。保留世界头 v1/v2 和工业子记录 /1、/2、/3 的读取。采用同一份区域状态，远处批进与近处逐步推进共享算法。跨区比较按同样的外部供给序列执行。

| 上游 | 下游 |
|---|---|
| 铁矿、煤 | 钢材供机械、汽车、造船、建筑 |
| 石灰石 | 水泥与钢材进入建筑 |
| 原油 | 炼化原料、运输燃料 |
| 塑料、橡胶 | 汽车使用两者，电子产品和消费品使用塑料 |
| 农作物 | 加工食品、冷运、包装零售 |
| 木材 | 纸浆、纸张、包装 |
| 电子元件 | 机器人、汽车、电子产品、家电、计算设备 |
| 机械 | 生产设备、维修备件、机器人 |

这里模拟区域有功缺口和分级限供，未计算交流潮流。燃气按出力计需求，供应量用资源系数表示。其它城市订单按区域汇总，图中的货车为停靠模型。货物按在途订单推进，未模拟逐车路网驾驶。厂区使用规划边界及设备净空碰撞。资料登记、配方和停放货车均不单独计入已可进入建筑、可完成行业或可驾驶交通。

### 12.3　M4–M8 视觉标准和模型

后续各阶段先用内置 image_gen 制作参考图，保留原图及提示词。依次应用 MengTo 的高模、模块建筑、金属、高分辨率纹理、写实室内和去模板化技能。先检查功能轮廓、尺度与遮挡，再看曲面分段、法兰、支撑、连接、接触阴影和材质。每轮用带验证层的实机画面对照原图。按 workflow-score-to-target 逐帧独立复评，构图、照明、材质各 3 分，细节 1 分，步长 0.5，目标每帧 7.5 分以上，争取 8.5 分。实机测试与主观评分分开记录。

| 参考图（相对 `build/reference-sheets/m4/`） | 对应对象 |
|---|---|
| `power_plant_exterior_switchyard_ref.png` | 汽机房、余热回收、冷却塔、变压器散热片、陶瓷套管和格构门架 |
| `turbine_hall_and_control_room_ref.png` | 分体机壳、联轴器、检修平台、行车、给水泵和多屏控制室 |
| `freight_truck_and_stockyard_ref.png` | 牵引车、半挂车、集装箱、钢材和散货堆场 |

模型来自 `game/industrial/{power_station,stockyard,surfaces,view}.cpp`。首版逐图复核发现控制屏支架穿屏、警报色不同步、泵表盘朝向不佳、货车顶棚间隙、广场条纹和账本裁字。后续调整支架、屏幕状态、仪表朝向、驾驶室轮廓、地面接触及镜头站位。

### 12.4　验证记录

`build/colab-cache/run_m4_burst.sh` 使用 CPU High-RAM、GCC 14、Release 预设、`-O1 -DNDEBUG` 和公共预编译头，开启 `OMG_GRAPHICS_TESTS`。Vulkan 使用 Mesa llvmpipe。数据仅反映软件渲染与回放开销，GTX 1050 Ti 仍待实测。证据目录均相对 `build/colab-cache/`。

- 首轮 `m4.ILDafa` 中三项 M4 CPU 测试通过。图形回放因网格分层容器在遍历中提前释放而失败，改为遍历完成后清理。
- 第二轮 `m4.FFdmAg` 中 M4 4/4，总计 23/24。三条已有路线与新增路线均通过。旧档测试遗漏每种商品一行工序枚举，重建旧版槽的行数断言失败。修正测试夹具后，单独用读写器迁移 /1、/2、/3 通过。此轮图像保留在 `m4-before/`。
- 当日常规额度接近上限时暂停，用户临时追加 3 小时。恢复工具链的 `m4.JHmHae` 在安装依赖时收到终止信号，手动关停并核空，未计入测试轮次。脚本随后增加 TERM、HUP、INT 退出处理，保留 EXIT 停机陷阱。
- `m4.HanEbE` 通过 24/24，旧档迁移通过。独立复评均分 7.56，01 厂房挡住排气筒、06 左侧 HUD 挡住泵站屏幕，两帧各 7 分。调整外景、管塔、屏幕材质和 HUD 锚点。
- `m4.ChPDpp` 通过 24/24，独立复评均分 7.81。波纹管端面外露，吊钩遮住货场门楣。补齐接线盒、压紧接头和穿墙法兰，升高吊钩，对齐账本列。
- **末轮 `m4.IBbCIg/evidence/`**，GCC 14.2.0，8 vCPU，内存 54750392320 B，llvmpipe LLVM 20.1.2，Vulkan API 1.4.318。验证层启用核心与同步校验。四条图形路线及重启的日志中 Vulkan 错误 0、警告 0，`validation.log` 为 0 字节。编译器另报既有 `metro/land_use.cpp:217` 的可选公园坐标可能未初始化警告。未改该模块。

| 末轮 CTest | 通过 | 失败 | 跳过 | 实耗 | 证据 |
|---|---:|---:|---:|---:|---|
| M4 新增 | 4 | 0 | 0 | 63.72 s | `m4.xml`、`m4.log` |
| M1–M3 CPU 与世界存档 | 17 | 0 | 0 | 16.54 s | `regressions.xml`、`regressions.log` |
| M1–M3 图形回放 | 3 | 0 | 0 | 102.05 s | `routes.xml`、`routes.log` |
| 合计 | **24** | **0** | **0** | 182.31 s | M1 8、M2 6、M3 5、M4 4、世界存档 1 |

- `energy.grid_and_plants` 检查八类场址、容量、输配电瓶颈、故障、限供、停站、处理与回收、机器人暂停和恢复。`industry.supply_chain_conservation` 检查配方产出与分桶守恒、钢材划转、紧急备件外援、满仓、断矿耗库存、复产、400 步批进与逐步等价及接单锁价。
- `employment.multi_career_m4` 检查六职业累计 1720.00 元、各 1 个合格单位和 10 XP、各等级阈值、重复验收、停站后 86400 个后台周期无额外工资，重载后逐字段相等。六职业汇总包含直接驱动工序的 CPU 测试。矿床与园区各 128 种子回归通过，M4 未做 128 个不同电站选址的场景验证。
- `runtime.m4_energy_supply_loop` 用时 57.18 s。矿工交车 1 吨收 120.00 元，巡检遭遇 69 MW 供电、23.7 MW 缺口，M01 暂停位为 2。巡检验收恢复供电后钱包 370.00 元。泵故障位 128，第一次复检被拒，返工后单次收入 300.00 元。返家读档时钢材累计产出 132 吨当量，钱包 67000 分、3 张回执。别名入口再启动读到 revision 11。M1、M2、M3 各自的图形路线分别耗时 29.96、30.22、41.87 s。没有在本轮重跑全仓 CTest 或其它 GPU 路线。
- `energy.log`、`profile.csv` 和 `m4.log` 记录 8 个回放节点，平均墙钟 4897.289 ms，frame_ms 中位数 839.952，首节点 32128.5 ms 包含前置路线、场景创建及上传。峰值设备本地分配 326307304 B，主回放进程峰值 RSS 2026432 KiB。节点统计包含非连续的游戏推进和抓帧，不能据此换算持续游戏帧率。
- `[Plant meshes]` 中厂房和外场 238054、升压场 307788、汽机列 294864、控制室 42928、给水泵 47610、货场 412968，六组共 1344212 个三角形，另有切换显示的 SCADA 屏和灯。牵引车、半挂和载箱在构造函数级网格计数为 162638，已计入货场。屏幕单线图随限供状态切换，负荷曲线和仪表背景为示意纹理，供需数值和工单读数由 HUD 显示。

### 12.5　1280×720 实拍复核

下表文件相对 `build/m4-previews/`。每张均核对原始参考，08 另对照 M2 的住宅返程帧。整帧可见三角形计数含其它场景实例，不含阴影通道。评分按构图、照明、材质、细节顺序列出。

| 文件 | 首版总分 | 末轮分项 | 总分 | 可见三角形 | frame_ms | 对照记录 |
|---|---:|---|---:|---:|---:|---|
| `01_power_plant_exterior_and_cooling.png` | 6.5 | 2.5 / 2 / 2 / 1 | 7.5 | 1876250 | 32128.5 | 两根排气筒、冷却塔与门内汽机可辨。地坪投影较浅，光伏在升压场后方。 |
| `02_hv_switchyard_transformers.png` | 7.5 | 2.5 / 2 / 2.5 / 1 | 8 | 1677118 | 829.426 | 瓷套、风罩、散热片和母线清晰。近处护栏挡住部分底座。 |
| `03_turbine_hall_interior.png` | 8 | 2.5 / 2 / 2.5 / 1 | 8 | 1179676 | 926.803 | 手轮、螺栓、栈道与桥吊清晰，机壳磨耗较均匀。 |
| `04_power_control_room_and_checklist_hud.png` | 6 | 3 / 2 / 2 / 1 | 8 | 1108954 | 817.880 | 屏幕支架已后置，仪表与负荷图分区清楚，左右副屏仍有重复。 |
| `05_grid_brownout_pause_reason.png` | 6.5 | 2.5 / 2 / 2 / 1 | 7.5 | 1119314 | 757.416 | 红色馈线与缺口 23.7 MW、M01 暂停一致。图右边缘部分副屏出画。 |
| `06_fault_repair_work_order.png` | 6.5 | 3 / 2 / 2 / 1 | 8 | 1694666 | 850.478 | 表盘、报警灯和操作屏无遮挡，双波纹管接入四螺钉接线盒。弯管局部偏暗。 |
| `07_supply_chain_freight_and_stockyard.png` | 6 | 3 / 2 / 2 / 1 | 8 | 1431774 | 630.370 | 吊具避开驾驶室和门楣，钢卷配托木。轮胎接地阴影及风挡反射较弱。 |
| `08_multi_career_ledger_and_m1_regression.png` | 7.5 | 3 / 2 / 2 / 1 | 8 | 2148478 | 2225.890 | 账本列对齐，三笔金额、职业与等级完整，门框和公交与 M2 返程一致。 |

独立复评从首版 54.5/80 增至 63/80，末轮均分 **7.875/10**，8/8 帧达到 7.5。对照静帧未见明显穿插。运动中的闪烁和其余机位尚待实机巡检。用户视觉验收另计。

### 12.6　能力计数

| 范围 | 已登记 | 已实现生成 | 已进入运行时 | 可进入 | 可交互 | 可完成任务 | 已通过测试 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 建筑 | 12 | 12 | 12 | 12 | 6 | 6 | 6 |
| 行业 | 6 | 6 | 6 | 6 | 4 | 4 | 4 |
| 职业 | 7 | 6 | 6 | 6 | 6 | 6 | 6 |
| 交通方式 | 4 | 3 | 3 | 3 | 3 | 3 | 2 |

继承第 10.5 节口径。电站、控制室及升压场合计一座设施，新增能源行业，巡检与维修分别计一个可玩职业。厂外汇总配方与场内停放车辆不增加交通和职业计数。末轮脚本退出后 `/root/.local/bin/colab sessions` 返回 `No active sessions found on server.`。临时授权后按分配和释放日志估算共约 21 分 45 秒，未用完临时额度。

## 13　M5 工业城区与城市公共交通

M4 经用户验收后，已在 main 本地建立检查点 `8eaa7e7190d6377a9a68ffaa58df95b07054f1b39fbaa3111c64b9bf78f77573`。本节记录 2026-12-18 的 M5 工作区版本，未提交 M5，也未推送。

### 13.1　入口与换乘

```sh
build/release/omg_runtime --planet --play --study industrial-city --world-save build/industrial.world
build/release/omg_runtime --settlement study-industrial-city --play --world-save build/industrial.world

# 自动回放使用全新目录，避免覆盖游玩进度
run=$(mktemp -d build/m5.XXXXXX)
build/release/omg_runtime --planet --play --study industrial-city --world-save "$run/city.world" \
  --transit-replay --headless --validation --frames 8 --size 1280x720 \
  --capture-sequence "$run/seq" --profile "$run/profile.csv"
```

- 住宅出门后乘 B1 到汽车园。沿厂前通道向西走到矿区、发电区共用道路末端，进入新城区。步行时按 O 查看分区、换乘点及高铁预留走廊。地图从实际站点和路径采样，同走廊线路在屏幕上错开，颜色表示服务，不表示道路宽度。
- 到 Works 的 B2 站岛，在停车开门时按 E 上车。到 Central 后在门边按 E 下车，过街进入 A 口。沿中央台阶下到站厅，在闸机前按 E 刷卡，继续下到站台，等车门和屏蔽门同步打开。乘车时可在车内走动，地铁可穿过贯通道。下车前走到开启的门边再按 E。
- 公交 2.00 元，地铁进闸 3.00 元。测区交通卡初值 100.00 元，在 B1 站旁或新城区主路旁按 R 免费续卡，和工资钱包分账。满载或未开门不能登车。站牌显示下一班的分钟数，公交 HUD 显示距离和候车秒数。
- 在 B2、B3 或地铁端站上车后按 Tab 接单。按 E 授权发车，到中途站按 E 核验，再按 E 授权下一段，终点停车开门后按 E 交班结算。J 交给 NPC 或恢复，已核验的区段保留，未完成区段要从指派站重新授权。X 放弃。F5 保存，F2 读档，Enter 查账。B1 保留原有驾驶模拟和乘客操作，司机任务在新线路办理。
- 司机采用发车授权、自动循线制动和到站交接。没有手动油门、制动或信号联锁驾驶台。单次交接为一个计件单位。公交司机基价 200.00 元，地铁司机 350.00 元，沿用接单时冻结的技能系数。等待、晚点、暂停、NPC 接手均不结算，完成两段并交班才计薪。

### 13.2　城区、车辆和存档

| 范围 | 实现与实测边界 |
|---|---|
| 城区 | `engine/transport/network.*` 以实测布局 ID 派生片区中心、地块标识、楼高、河岸绿带、枢纽间距。默认布局 6840592562488491575，50×50 街区，干路间距 192 米，新增 9.6×9.6 公里。9 个住宅、6 个商业、4 个工业片区，另有能源、科研和枢纽。汽车园、机械食品园按原建筑及工厂 ID 接入，沿用电站、升压场、三层科研楼及地下五层、三条自然洞穴和铁矿。旧测区由道路接在新城一侧。21562 个新增地块是可碰撞的分区建筑体量，只有既有功能设施和新枢纽具备相应室内空间。 |
| 公交 | `engine/transport/{bus,timetable,passenger}.*` 共用线路、站点、边、票价、容量、停站、需求、相位和延误。B1 一辆车走原聚落道路。B2 两辆错时车往返机械食品园、Central 地铁站和商业区。B3 两辆车经科研电力方向、北住宅区、高铁枢纽，沿两条纵向道路和住宅横街回环。每车 48 人，客流按班次汇总。新线使用专设道路和确定性曲线，运营范围集中在换乘走廊，没有覆盖全部街区的逐人客流。 |
| 地铁 | `engine/transport/metro.*` 将 Works、Central、HSR / Power 三站和两段隧道接入 M3 占用索引。近线建筑另登记基础。站厅标高 −6 米，站台 −12 米，曲线区间最大下沉 2.9 米。单编组两辆车往返，定员 280 人。车辆坐标随线路切向及坡度变化，车内位置按车厢编号和局部坐标保存。四个站台开口与车门同步。连续通行走楼梯，两侧扶梯为静态模型。 |
| 货运 | `engine/transport/railway.*`、`engine/industry/supply_chain.*` 将 F1 矿区装车端和园区收货库接入区域钢厂原料库存。每班按剩余仓容装铁矿，最多 16 吨。装车同时记区域流入与在途，到站按递增运单号转入可用库存，重复交付不改变库存。停矿不装新货，断运或停站冻结在途进度。区域矿源和 M3 玩家有限矿床仍分账。钢材沿用 M4 配方与货运，集装箱平车未单独承运钢材。 |
| 高铁 | 站前通道、站厅、检票区、站台、轨道和预留走廊已建，`intercity_open == false`，车队数为零。站牌、地图、HUD 均标明 `INTERCITY NOT YET OPEN (M6)`。暂不能乘高铁跨城。 |
| 职业和存档 | `engine/employment/tasks.*`、`engine/industry/line.cpp`、`engine/persistence/{industrial_state.hpp,industrial_codec.hpp,world_save.cpp}`。八职业独立合格计数、XP、等级和考试记录。世界头仍为 `OMG-WORLD-3`，工业子记录升级到 `industrial-city/5`。保存时钟、延误、交通卡、过闸状态、乘客附着、司机任务区段、货运在途和回执。沿用原子写入和 .prev 恢复，保留世界 v1/v2 和工业 /1 至 /4 读取。 |

运行时接线见 `game/runtime/{main.cpp,runtime.hpp}` 和 `game/industrial/{commute,transit,transit_replay,transit_map,view,hud}.cpp`。建模与材质见同目录 `{models.hpp,district.cpp,metro.cpp,railway.cpp,coach.cpp,surfaces.cpp}` 和 `shaders/material/home.frag`。复用 M1 公交车体。站台先完成不透明物体的深度写入，再从远到近合成玻璃。屏蔽门按几何法线与实际灯带间距估算倒影。

### 13.3　验证、性能与几何

末轮为 `build/colab-cache/m5.JIfjGA/`，以 `build/colab-cache/run_m5_burst.sh` 自停，远端命令见该轮 `remote.sh`。Colab CPU High-RAM，8 vCPU、54750392320 字节内存，GCC 14.2.0，Vulkan 1.4.318，Mesa llvmpipe（LLVM 20.1.2，256 位）。Release 配置沿用远端 -O1、-DNDEBUG 与公共预编译头，未在本地主机编译运行整套游戏。

```sh
cmake --preset release -DCMAKE_CXX_COMPILER=g++-14 -DOMG_GRAPHICS_TESTS=ON -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG -include /content/common.hpp"
cmake --build --preset release -j 8 --target omg_runtime omg_transit_tests omg_energy_tests omg_underground_tests omg_campus_tests omg_industrial_tests omg_world_save_tests -- -k 0
ctest --preset release --no-tests=error -j8 --output-on-failure -R '^(transport\.city_network_m5|transport\.metro_and_transfers|transport\.freight_rail_and_drivers|runtime\.m5_multimodal_transit)$' --output-junit /content/my-game/evidence/m5.xml
```

| 测试组 | 通过 | 失败 | 跳过 | 墙钟秒 | 证据文件 |
|---|---:|---:|---:|---:|---|
| M5 三项 CPU 和一项 Vulkan | 4 | 0 | 0 | 49.39 | m5.xml、m5.log |
| M4 能源与供应链 | 4 | 0 | 0 | 29.83 | m4.xml、m4.log |
| M1–M3 CPU 与世界存档 | 17 | 0 | 0 | 12.17 | regressions.xml、regressions.log |
| M1–M3 图形路线 | 3 | 0 | 0 | 68.21 | routes.xml、routes.log |
| 合计 | **28** | **0** | **0** | **159.60** | 其中图形 5/5 |

- `tests/transit.cpp` 验证默认城区重建、变更种子、环线采样、地铁与原设施占用冲突、21562 个地块基础与五个地铁区段的逐对检查、两方向四门对齐、错过班次、满载拒绝、曲坡重基、货运冻结与重复交付、NPC 接手不计薪、八职业等级阈值和整条路线存档。
- `tests/transit_walk.py` 驱动真实输入。住宅乘 B1，走到 B2，乘至 Central，步行下站刷卡，乘地铁至 Works。跨车厢往返后在隧道中存读并逐字段比较，观察 F1 到达和交付。地铁执乘至高铁站，步入站台，再执乘 B3 返程，转 B1 回家。第七帧 35000 分、一张回执，第八帧 55000 分、两张回执。累计铁路入库 290 吨。末次重载后用 settlement 别名重新启动。原路线各自独立回归。
- 五条图形路线检测核心和同步验证，`validation.log` 为空，0 条 Vulkan 错误和警告。GCC 另报已有聚落布局中 GLM 向量可能未初始化的两条警告。本轮没有运行全仓 CTest，也未复测 M0 的三项旧失败。
- `transit.log` 八帧平均墙钟 4128.314 ms，`profile.csv` 中位 557.075 ms。前两帧分别为 15272.1 和 13933.7 ms，包含首载、着色器准备、资源上传和跨时段输入推进。峰值 RSS 2180888 KiB，最大 device_local_bytes 308743316。该数据反映软件渲染回放成本，不能推算 GTX 1050 Ti 4 GB 连续帧率。
- 按最终网格索引数除以 3 统计。街道及入口组件 53640，站厅、楼梯及闸翼组件 92982，站台、屏蔽门扇及背墙组件 32724，隧道单节 1680。地铁车体 148840、车头 16598、单门扇 638、贯通道 10080，两车两端十六扇门合计 351164，另绘目的地牌。机车 116760，单漏斗车 60564，单车矿料 2737，平车 56856，满载编组 363519。侧线和收货库 178574，高铁站 289624。

### 13.4　画面证据与复评

先用内置 image_gen 生成参考图，再按 MengTo 高精度模型、模块建筑、金属与高分辨率材质、室内、车辆建模和评分工作流制作。参考图与同名提示词文本在 `build/reference-sheets/m5/`。01 为运行时地图，按线路可读性和用地关系评估。02–03 对照 `metro_entrance_concourse_ref.png`，04–05 对照 `metro_platform_train_ref.png`，06–07 对照 `freight_rail_and_hsr_ref.png`。08 对照已验收的 M4 住宅回程画面。

全部截图位于 `build/m5-previews/`，分辨率 1280×720。下表评分顺序为构图 /3、照明 /3、材质 /3、细节 /1。整帧三角形计入实例、不计阴影。分数为独立目视复评，不能代替功能验证或用户验收。

| 文件 | 可见三角形 | 分项 | 初版 → 末轮 | 复核记录 |
|---|---:|---|---|---|
| 01_city_10km_transit_overview.png | 2016750 | 3 / 2 / 2 / 1 | 1.5 → 8 | 色块、旧区路网和线路分开。远景细密楼群有锯齿。 |
| 02_multi_bus_transfer_hub.png | 1305051 | 2.5 / 2 / 2 / 1 | 5.5 → 7.5 | B2 车门和后方 B3 清楚。近车遮住入口横牌左端，立牌小字较远。 |
| 03_metro_concourse_faregates.png | 128810 | 3 / 2 / 2 / 1 | 6 → 8 | 票机和闸机对位。闸翼反光较弱。 |
| 04_metro_platform_train_arrival.png | 446834 | 2.5 / 2 / 2.5 / 1 | 5.5 → 8 | 屏蔽门与车门对齐。平板玻璃重复波纹已消除，地砖倒影较弱。 |
| 05_metro_cabin_in_tunnel.png | 381200 | 2.5 / 2.5 / 2 / 1 | 7 → 8 | 贯通道、座椅和隧道灯带可辨。车窗内反射较少。 |
| 06_freight_train_mine_to_factory.png | 1026275 | 2.5 / 2.5 / 2 / 1 | 5 → 8 | 轮轨接触和收货牌朝向已核对。近景道砟形状仍重复。 |
| 07_hsr_station_initial_hub.png | 824888 | 2.5 / 2.5 / 2 / 1 | 4.5 → 8 | 停运标识无遮挡，远端门厅细节较少。 |
| 08_transit_driver_payout_and_m1_regression.png | 2148478 | 2.5 / 2 / 2 / 1 | 7.5 → 7.5 | 回家重载后两笔合计 550.00 元。账本将订单和职业分组展示，逐笔对应见回放日志。 |

六轮目录依次为 `m5.lPmofi`、`m5.nogHfk`、`m5.NnCEhn`、`m5.odbcOn`、`m5.ehBdJn`、`m5.JIfjGA`，位于 `build/colab-cache/`。均分分别为 5.31、6.75、7.31、7.56、7.81、7.88。依次处理总览雾化、下沉轨道、门位和贯通道、货站镜像字与道砟、前景遮挡和透明物体绘制顺序、平面玻璃反射。末轮已逐帧核对，03、05、07、08 与第五轮文件逐字节一致。脚本使用 EXIT 陷阱停止 omg-build，末轮结束后 `/root/.local/bin/colab sessions` 返回 `No active sessions found on server.`。

### 13.5　能力计数

| 范围 | 已登记 | 已实现生成 | 已进入运行时 | 可进入 | 可交互 | 可完成任务 | 已通过测试 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 建筑 | 14 | 14 | 14 | 14 | 7 | 7 | 7 |
| 行业 | 7 | 7 | 7 | 7 | 5 | 5 | 5 |
| 职业 | 8 | 8 | 8 | 8 | 8 | 8 | 8 |
| 交通方式 | 6 | 5 | 5 | 4 | 4 | 4 | 3 |

沿用第 5 节工业路线端到端验收口径。建筑新增地铁站和高铁站两种，只有地铁站计入可交互和司机任务。行业增加交通运输，公交司机由登记转为可玩，新增地铁司机。交通将原“轨道”拆为地铁、货运铁路和高铁，与步行、小汽车、公交合计六种。F1 有运行时货运测试，玩家不能登乘或接货运驾驶任务。高铁只有站房和预留线，不计运营。工业路线的三种端到端交通方式为步行、公交、地铁。

## 14　M6 城际铁路与高速铁路

已按用户指定的提交说明，将验收通过的 M5 在 main 本地提交为 `86ddf1642580eb479cbaa211fa5e6ea5fa4277d6ef5e1bb03d2035ed087679dc`。仓库未配置作者，单次提交用 Codex 与 codex@localhost。M6 保留在工作区，未推送。

### 14.1　乘车、接班与回放

```bash
# 手动游玩，两种入口共用存档
build/release/omg_runtime --planet --play --study industrial-city --world-save build/industrial.world
build/release/omg_runtime --settlement study-industrial-city --play --world-save build/industrial.world

# 自动回放只用新目录
run=$(mktemp -d build/m6.XXXXXX)
build/release/omg_runtime --planet --play --study industrial-city --world-save "$run/city.world" \
  --hsr-replay --headless --validation --frames 8 --size 1280x720 \
  --capture-sequence "$run/seq" --profile "$run/profile.csv"
```

1. 沿第 13.1 节的 B1、B2、M1 路线到地铁 HSR / Power 站，出站到拱顶高铁站。站牌显示 `HSR INTERCITY OPEN — G101 TO HARBOR CITY`。在站厅闸机前按 E 刷交通卡，G101 票价 20.00 元。重复刷卡不重复扣款。按 HUD 的 BAY 距离找车门，停车开门后按 E 上车，车票随即核销。终点免费出闸，返程另购票。
2. 车上用 WASD 行走，鼠标左键拖动或方向键看窗外。座位排按空格坐下或起身，O 切换追车视角，进隧道时回到车内。门打开后走到站台侧门口按 E 下车。F5 存档，F2 读档。港城出站可在站前 H6 首门上车，往返滨水区，单次 2.00 元。K201 在另一侧普客站台上车刷卡，10.00 元。测区按 R 续交通卡，与个人工资分账。
3. 端站停稳开门后，从车内沿过道走到前端，工业城出发约 +37 米，港城出发约 −37 米。按 Tab 接管驾驶室。折返最初 5 秒锁闭进路，待放行按 E 授权。按 F 限速，R 解除。运行图和 ATP 自动控制牵引、加减速及站前防护。按行程计算，两段 240 km/h 限速区分别为 7424–9472 米和 15104–17152 米。回放在 6200 米和 13800 米附近按 F，10100 米附近解除第一段限速，剩余 5400 米内再按 F 启用对标停车，终点按 E 交班。
4. 也可在最后 15 米内按 F 手动停车。闯红、漏限速、未按规则停车或误差超过 1 米均退回重跑。合格质量基点为 10000 减去停车误差米数乘 500 后的四舍五入值。沿用接单冻结报价、整数分和唯一结算键。J 交给 NPC，端站再按 J 开始完整新行程。NPC 代跑不计薪。X 放弃，Enter 查账。没有按等待、晚点或时长发薪。
5. 主回放以乘客身份去港城，在港城换乘 H6 并观察货场，再驾驶 G101 返回工业城，乘 B3、B1 回住宅查账。普客分支在 CPU 测试中单独从货场观察台走到 K201，扣票、进入车厢、过道行走、到工业城下车。八张图片按展示主题编号，实际录制顺序为 01、02、03、06、07、05、04、08。

### 14.2　工程范围与存档

| 能力 | 状态 | 实现和验证边界 |
|---|---|---|
| 两座城市 | 已可游玩 | `engine/world/harbor.cpp:3–52` 复用 District、Plot、Zone、派生 ID 与工业测区坐标。工业城 21562 个地块。港城 ID 10737456570548128406，独立生成 20 个分区、988 个地块，街区范围约 3.07 × 3.07 km。有滨水道路、街区碰撞、普客站、货场、波浪顶站厅、闸机、站台和可上下车的 H6。普通楼群提供体量和占地，未逐栋制作室内。 |
| 城际线与占用 | 已可游玩 | `engine/transport/intercity.cpp:15–170`、`game/industrial/corridor.cpp`。中心里程 24576 米，高铁双线间距 5.2 米，另设 K201、F2 分线。回程通过两端道岔换线。每 4 米采样四条线路，测区最小曲率半径约 7833.28 米，最大坡度约 8.49‰。15360–17152 米为隧道段，M3 索引登记两处保守包络，逐项检测无冲突。 |
| 运行与信号 | 已可游玩 | 60 Hz 分段加减速运行图。G101 峰值 300 km/h，进站区间 144 km/h，桥隧限制 240 km/h。K201 峰值 144 km/h，F2 为 100 km/h。512 米闭塞分区、邻区预告、折返进路锁闭、停电停驶。每种城际服务各一列往返，尚无多列同线追踪、越行或复杂联锁。 |
| 动态客室与预取 | 已可游玩 | `engine/world/rail_stream.cpp:5–89`、`engine/transport/intercity.cpp:324–360`、`game/industrial/intercity.cpp:14–58`。128 米一页，8 米一断面，优先驻留本车及周边页，按方向预取线路、地形、轨面支承、桥隧和站区数据。步行 256 米，接驳车 512 米加 6 秒车程，普客 768 米加 12 秒车程，高铁 1024 米加 18 秒车程，300 km/h 时约 2524 米。车厢局部坐标和贯通道两端插值控制站立、就座与朝向。检查前后支承，缺页暂停行程计时。运行时按需同步建网格，未做异步磁盘吞吐压力试验。 |
| F2 钢材运输 | 已有部分实现 | `engine/transport/intercity.cpp:172–213` 从 M4 可用或完工钢材转入待装和在途，停运冻结，港城按运单号只入库一次。末轮单号 2 带 6 吨钢材以 0.285 m/s 进站，库存从 6 吨增到 12 吨。有实体机车和六节平车，仅工业城发往港城单向载货，回程空车。港城收货库存未接入第二套工厂消费循环。 |
| 高铁司机 | 已可游玩 | `engine/employment/tasks.hpp`、`engine/transport/intercity.cpp:214–323`、`game/industrial/intercity.cpp`。第 9 项独立职业，共用 Lv.1–8、经验、返工和账本。实测正确交班入账 120000 分、合格 1 单、10 XP、1 张凭据。手动限速会使列车在允许 300 km/h 的区间降至 240 km/h，时间变化不影响报价。驾驶台采用辅助驾驶，压力表示意，不模拟全套列车气路。 |
| 移动中恢复 | 已可游玩 | `engine/persistence/world_save.cpp:220–224,288–294`、`industrial_codec.hpp:135–147,260–292`、`game/industrial/commute.cpp:49–121`。外层保留 OMG-WORLD-3，工业子段升为 industrial-city/6。保存车型及稳定车辆 ID、局部位置、就座、朝向、司机任务、运行图整拍及分数拍、限速器、延迟、票证与运单。由同一运行图还原方向、里程和速度，读档核对车体与世界坐标并补齐预取页。普通 v1/v2 和同布局工业 /1–/5 兼容，沿用第 7 节的场址限制。 |

存档测试覆盖高架站立 10497.1 米、76.6454 m/s，隧道就座 15610.2 米、66.6667 m/s，返程驾驶室 16075.9 米、−66.6667 m/s，以及回家后账本。CPU 测试逐项比较恢复状态及下一拍，图形测试以别名入口另起进程读档渲染。旧工业版本样本由 `tests/underground.cpp` 重建行布局和校验码。未遍历所有历史玩家存档。

### 14.3　构建、测试和性能

使用 `build/colab-cache/run_m6_burst.sh` 上传工作区快照，脚本以 `trap '/root/.local/bin/colab stop -s omg-build || true' EXIT` 自停。末轮目录 `build/colab-cache/m6.jGOLhN/` 包含原始构建脚本、源码压缩包及摘要。已对照本地逐字节校验上传包内的 744 个文件。构建时仅见旧城区 OpenSpace 的两条 GCC 可能未初始化警告，Vulkan 核心与同步验证无警告和错误。

```bash
bash build/colab-cache/run_m6_burst.sh
/root/.local/bin/colab sessions
# 远端先编译预编译头 /content/common.hpp，再执行以下配置和构建
cmake --preset release -DCMAKE_CXX_COMPILER=g++-14 -DOMG_GRAPHICS_TESTS=ON \
  -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG -include /content/common.hpp"
cmake --build --preset release -j 8 --target omg_runtime omg_hsr_tests omg_transit_tests \
  omg_energy_tests omg_underground_tests omg_campus_tests omg_industrial_tests omg_world_save_tests -- -k 0
ctest --preset release --no-tests=error -j8 --output-on-failure \
  -R '^(transport\.intercity_hsr_corridor|transport\.hsr_riding_prefetch_save|employment\.hsr_driver_piecework|runtime\.m6_intercity_hsr)$' \
  --output-junit /content/my-game/evidence/m6.xml
```

| 选测组 | 通过 | 失败 | 跳过 | 证据（末轮 evidence 目录） |
|---|---:|---:|---:|---|
| M6 走廊、乘坐预取读档、高铁司机、城际回放 | 4 | 0 | 0 | m6.xml、m6.log、hsr.log |
| M5 城区交通 | 4 | 0 | 0 | m5.xml |
| M4 能源与供应链 | 4 | 0 | 0 | m4.xml |
| M1–M3 CPU 与 planet.world_save | 17 | 0 | 0 | regressions.xml |
| M1–M3 Vulkan 回放 | 3 | 0 | 0 | routes.xml |
| 合计 | 32 | 0 | 0 | 其中图形回放 6/6，validation.log 为 0 字节 |

- 新增测试入口为 `CMakeLists.txt:373–383`、`tests/hsr.cpp`、`tests/hsr_walk.py`。全程检查 K201/F2 逐拍位移和速度峰值，G101 每 11 拍检查限速、预取、支承和换原点往返误差，另采样三处跨车厢接缝。模拟缺页、停电、红灯、交给 NPC、复跑、手动停车误差和重复提交。测试范围限上述 32 项，未重跑全库，M0 三项历史失败状态未重判。
- 末轮 Colab CPU High-RAM，8 vCPU、约 50 GiB 内存，GCC 14.2，Mesa llvmpipe（LLVM 20.1.2，Vulkan API 1.4.318），SDL3 dummy。M6 图形用例 139.83 秒，含主回放与独立重启。1280×720 主回放日志给出 mean_wall_ms 7035.888、last_gpu_ms 1184.166，profile.csv 的 frame_ms 中位数 2018.035，首帧 37641.1 ms。子进程峰值 RSS 2869040 KiB，设备本地分配峰值 355920404 字节。数据包含跳时模拟、模型构建、软件渲染与抓图，不能换算为 GTX 1050 Ti 或其他独显的游玩帧率。
- 八轮目录依次为 `m6.DfpBlo`、`m6.mOHiaM`、`m6.gDCbcE`、`m6.LlMHDm`、`m6.eJJKlB`、`m6.GmkOpb`、`m6.KcOdFm`、`m6.jGOLhN`。首轮暴露车头退化顶点与冷启动缺页，第三轮货场空轨暴露 F2 停站时长下溢。后续修正运行图并增加连续位移检查。末轮验证进闸重复刷卡、车票核销、原票拒绝再登车和免费出闸。脚本退出后查询返回 `No active sessions found on server.`。

### 14.4　模型、参考图与逐帧复评

按 image_gen 参考图先行与 MengTo 的模型、模块建筑、金属、纹理、室内、车辆及评分流程制作。原图与同名提示词文本位于 `build/reference-sheets/m6/`。01、02 对照 `hsr_bullet_train_viaduct_ref.png`，03、04 对照 `hsr_cabin_and_cockpit_ref.png`，06、07 对照 `city_b_hsr_terminal_plaza_ref.png`。05 对照高架参考的轮轨与车身材质及已验收的 M5 机车，08 与 M5 住宅回程图核对。

- `game/industrial/bullet.cpp:87,222,311,389` 生成放样车鼻、导风罩、转向架、座椅、折叠桌、行李架、受电弓和操纵台。按末轮日志，G101 四节全细节静态装配约 1684504 个三角形。计数为两套中间车壳、端车半壳、端部内饰、车鼻、客室与驾驶台，加 128 个座位、12 扇门、3 个贯通道和一套受电弓。单车鼻 131158，单座 7712，单驾驶台 48780。动态屏幕、距离裁剪与阴影另计。
- `game/industrial/railway.cpp`、`harbor.cpp`、`corridor.cpp`、`surfaces.cpp` 与 `shaders/material/{home,mesh}.frag` 实现钢桁架拱顶、木肋波浪顶、车窗反射、桥墩承台、坡面三向投影、货场灯组、站牌和接触阴影。工业城站模型 320388，港城站及站前设施 312642，普客站及货场 20740，机车 151416。以下可见三角形按回放日志重排，含实例，不含阴影。

| build/m6-previews/ 中的文件 | 可见三角形 | 构图 /3、照明 /3、材质 /3、细节 /1 | 初版 → 末轮 | 核对与限制 |
|---|---:|---|---|---|
| 01_city_a_hsr_departure_platform.png | 2046938 | 2.5 / 2 / 2 / 1 | 6 → 7.5 | 开通牌、车头和雨棚影完整，地砖反光弱。 |
| 02_hsr_train_viaduct_exterior.png | 1805940 | 2.5 / 2 / 2 / 1 | 3 → 7.5 | 桥墩与承台入地，山坡纵向拉伸减轻，林地色调较均一。 |
| 03_hsr_passenger_cabin_window_view.png | 1806644 | 2.5 / 2 / 2 / 1 | 6 → 7.5 | 300 km/h、桌板与两侧窗景可见。顶灯偏白，过道明暗变化较小。 |
| 04_hsr_driver_cockpit_signals.png | 1318846 | 2.5 / 2 / 2 / 1 | 5.5 → 7.5 | 速度、限速、放行灯无遮挡。手柄接触阴影弱。 |
| 05_intercity_conventional_and_freight.png | 2987990 | 2.5 / 2 / 2 / 1 | 5 → 7.5 | 机车、载钢平车、普客和吊具可辨。灯圈及窗框存在锯齿。 |
| 06_city_b_hsr_terminal_arrival.png | 2102826 | 2.5 / 2 / 2 / 1 | 6.5 → 7.5 | 港城站名和木肋棚顶清楚。细梁、盲道边缘有锯齿。 |
| 07_city_b_plaza_and_local_bus.png | 1113788 | 2.5 / 2 / 2 / 1 | 5 → 7.5 | 站名、H6 与车底落影可辨。玻璃幕墙偏通透。 |
| 08_hsr_driver_payout_and_m1_regression.png | 2148478 | 3 / 2 / 2 / 1 | 7 → 8 | 返程方向、1200.00 元与余额一致，面板底部留白偏多。 |

已逐帧查看原图并独立复评，末轮平均 7.5625/10。01–05、07–08 与第七轮逐字节相同，06 新增一次拒绝登车输入后重新查看，分数不变。静帧评分不代表动态抗锯齿、帧率或用户验收。

### 14.5　能力计数

| 范围 | 已登记 | 已实现生成 | 已进入运行时 | 可进入 | 可交互 | 可完成任务 | 已通过测试 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 建筑 | 15 | 15 | 15 | 15 | 9 | 8 | 9 |
| 行业 | 7 | 7 | 7 | 7 | 5 | 5 | 5 |
| 职业 | 9 | 9 | 9 | 9 | 9 | 9 | 9 |
| 交通方式 | 7 | 7 | 7 | 6 | 6 | 5 | 5 |

按第 13.5 节口径，普客站新增一种建筑，高铁站转为可乘、可接班。两站均通过端到端乘车验证。职业新增高铁司机。交通新增普客，高铁转为运营，H6 计入公交，F2 归入货运铁路。工业路线端到端交通计步行、公交、地铁、高铁与普客。没有玩家货运司机任务。

## 15　M7 航空、机场、港口与跨大陆运输

已按用户指定说明把 M6 单独提交至本地 main，提交号为 `9ba1899337ec6ed20a64fdb84d25d77ffb6b7ff62147a040321e38c9b8f72d98`。仓库未配置作者，单次提交使用 Codex 与 codex@localhost。M7 保留为工作区变更，未推送。

### 15.1　操作和复现

从新档乘 B1、M1 及 G101 前往港城，沿用第 13、14 节换乘路线。以下两个入口指向同一测区。回放用独立文件名，避免覆盖手动游玩的进度。

```sh
build/release/omg_runtime --planet --play --study industrial-city --world-save build/m7-player.world
build/release/omg_runtime --settlement study-industrial-city --play --world-save build/m7-player.world

build/release/omg_runtime --planet --play --study industrial-city --headless --validation \
  --size 1280x720 --world-save build/m7-demo.world --aviation-replay --frames 8 \
  --capture-sequence build/m7-seq --profile build/m7-profile.csv
```

1. 港城高铁站出闸后，越过 H6 站前区，在 A1 前门开门期间按 E 上车，到机场等开门后再按 E 下车。沿坡道进厅，在 101 柜台按 E 值机，再到 A1 登机口按 E，步行穿过玻璃廊桥，到机门前按 E。
2. 进入客机后可沿过道走动、转头。座位区按空格在就座和站立间切换，坐好后按 E 启程。到达停机位后起身，走到过道前端约 +12 米处的右侧舱门按 E，步行通过廊桥和大厅至海外接驳站。ALP 有独立的机场至商务区往返车。
3. 选择飞行员时，出发前站到前舱约 +13 米处，按 Tab 接单、E 放行。按 HUD 提示，在约 126 节、巡航高度 10800 米、进近高度 300 米、拉平高度 12 米分别按 F。高度提示以米为单位，驾驶台高度表显示英尺。滑行到位后按 E 交班。漏项或超差不入账，按 J 在下一段完整重飞。飞行中 J 暂停或继续，R 交给 NPC，X 放弃。NPC 完成余段的订单只能重新执飞或放弃。
4. 在港城向东沿滨水道路抵达码头，去南侧货区按 E 发运 C1，回 W1 栈桥等靠泊，按 E 登船。走到另一端，靠泊后按 E 下船。F5 保存，F2 读取，回车看工资记录。客机和渡轮用 O 切换外景。G 切换快进，巡航最多 1200 倍、爬升与下降 120 倍、滑行和巴士、渡轮 24 倍，起飞滑跑及最后进近保持常速。倍率表示每次调用执行的固定步数，实际墙钟速度受机器吞吐限制。

### 15.2　实现和边界

| 能力 | 状态 | 代码和本轮证据 |
|---|---|---|
| 机场、跨洋选址、接驳 | 已可游玩 | `engine/transport/aviation.cpp:14–109,200–228`、`engine/world/harbor.cpp`、`game/industrial/airport.cpp:11–456`。按人口及需求分本地、区域、枢纽三级。HBA 为 3000 米跑道及 3 个机位，ALP 为 3600 米及 10 个机位。以港城所在行星切平面为起点，考察 48 个大圆方向，每 50 公里采样，检查水域连续距离、海拔和向内陆延伸的陆地。选中航程 2700 公里，连续海域采样累计 2650 公里。ALP 用区域种子形成 279 个楼体地块和街区，接驳线直线段 1120 米。 |
| 空中行程与窗外景观 | 已可游玩 | `engine/transport/aviation.cpp:110–199,229–264`、`game/industrial/global_view.cpp:26–53,193–535`、`shaders/material/mesh.frag`。停机、推出、滑出、滑跑、爬升、巡航、下降、进近、接地减速、滑入、到达共 11 相。巡航 230 米/秒。航路按 16 公里分页，前看 2 页加 480 秒航程，巡航时向前覆盖 8 页，保留上一页。按高度选行星瓦片层级 14、12、10、8，优先前方，终点用第 14 级。当前或紧邻页缺失时暂停推进飞机。高空用行星采样、行星曲率对应的球面坐标、轨道日照与两层程序云，近机场使用局部地形和城区。 |
| 机舱与飞行员 | 已可游玩 | `game/industrial/airliner.cpp:16–467`、`game/industrial/surfaces.cpp:692–783`、`engine/transport/aviation.cpp:265–320`、`engine/employment/tasks.hpp:9–80`。24 排 3+3，局部坐标绑定，双发风扇、机翼灯、收放起落架和五组屏幕。按运距和座级报价 3000、6000、15000 元，本线执行中档。四次确认产生检查位和基点扣分，偏差累计超过 600 基点或漏项则拒收。验收复用计件账本与十个独立职业档案。重飞保留实例和报价，暂停、等待、快进、NPC 接替均无计件收入。 |
| W1 双向渡轮 | 已可游玩 | `engine/transport/maritime.cpp:7–45,99–148`、`game/industrial/seaport.cpp:13–172`。两岸间距 1000 米。四组波形对首尾和两舷取样生成俯仰、横摇与升沉，附着、碰撞、镜头共用船体变换。停靠 1350 步，航行 7800 步。实测船体横轴竖向分量绝对值最大 0.029684。 |
| C1 货轮和港区 | 已有部分实现 | `engine/transport/maritime.cpp:46–98`、`game/industrial/seaport.cpp:173–353`、`game/industrial/global_view.cpp`。支轨连接 F2 货场和港区，岸桥吊具、码头、堆场及船体共用装卸进度。F2 港存一次最多划拨 12 吨，首分钟装船，航速按 12 米/秒计，抵达按提单号仅入账一次。核验 F2 累计发送减在途等于港存加 C1 在途加海外已交付。图形回放装入 12 吨，独立 CPU 测试完成一票 6 吨跨洋交货并拒绝提前及重复卸货。 |
| 保存、迁移与时钟 | 已可游玩 | `engine/persistence/world_save.cpp:222–224,291–295`、`engine/persistence/industrial_codec.hpp:54–90,151–162,275–316`、`game/industrial/commute.cpp:58–161,558–637`、`game/industrial/voyage.cpp:42–251`。沿用 OMG-WORLD-3，工业段写 industrial-city/7。保存载具 ID、航段、固定步、舱内位置、座位、朝向、检查位、扣分、接班、货量与提单。地心方向、姿态、高度、速度和飞行阶段由确定性航段与时钟恢复，复核附着点。快进仍逐步推进行星时钟、时刻表、生产和运输。 |

**范围说明**　飞行采用预定轨迹和驾驶检查点，玩家负责放行、操作时机与交班。没有自由操纵气动模型、复飞航线编辑或实时空管。机场仅 A1 开通登机，其他机位为设施。海外楼体提供外立面和地面碰撞，尚无逐楼室内。跨洋依据采样水带与陆地落点，未做全球大陆连通分量判定。预取缓存覆盖航路瓦片和地表数据，网格按需同步生成，未测试磁盘异步加载延迟。海面以波形、近似反射和尾流着色，C1 交付计入海外收货量。尚未模拟最后一段调车机、海外工厂消耗、整船玩家驾驶或可进入货舱。

### 15.3　验证与性能

末轮在北京时间 2026-12-19 完成。`bash build/colab-cache/run_m7_burst.sh` 使用 EXIT 陷阱停止 omg-build，`/root/.local/bin/colab sessions` 返回 `No active sessions found on server.`。结果目录 `build/colab-cache/m7.DlAmEo/evidence/`，上一级保存 console.log、remote.sh 和 src.sha256。上传压缩包 SHA-256 为 `2e2942d9147e695dff820c9734f7ff09c5a2584af69f110cd10174cc12dce348`，解包逐字节对照 757 个文件一致。构建参数和目标如下，预编译头内容及各组 CTest 正则见 remote.sh。

```sh
cmake --preset release -DCMAKE_CXX_COMPILER=g++-14 -DOMG_GRAPHICS_TESTS=ON -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG -include /content/common.hpp"
cmake --build --preset release -j 8 --target omg_runtime omg_aviation_tests omg_hsr_tests omg_transit_tests omg_energy_tests omg_underground_tests omg_campus_tests omg_industrial_tests omg_world_save_tests -- -k 0
ctest --preset release --no-tests=error -j8 --output-on-failure -R '^(transport\.aviation_and_flight|transport\.maritime_port_ferry|employment\.pilot_piecework|runtime\.m7_aviation_maritime)$'
```

| 组别 | 通过 | 失败 | 跳过 | 核验内容 |
|---|---:|---:|---:|---|
| M7 | 4 | 0 | 0 | 航路和快进等价、港航、飞行员、Vulkan 端到端 |
| M6、M5、M4 | 12 | 0 | 0 | 每期 3 项 CPU 和 1 项运行时回放 |
| 旧存档与 M1–M3 CPU | 17 | 0 | 0 | 含 planet.world_save、两组 128 种子及 industrial-city/1–6 重建迁移 |
| M1–M3 图形回放 | 3 | 0 | 0 | 通勤、园区、地下 |
| 选测合计 | 36 | 0 | 0 | 29 项 CPU，7 项图形，未跑全仓 CTest |

- `tests/aviation.cpp` 验证双向轨迹、换乘、船舶局部系、加速逐步对比、报价、重飞、重复交班、低质量拉平和 NPC 接班。第二次合格任务质量 98.8%，两次累计 11928.00 元。在驾驶巡航存档的独立分支，暂停、保存并重新构造会话，再交给 NPC 飞至停机位，合格数与账目均为零。重新接飞时保留原任务实例。
- `tests/aviation_walk.py` 和 `game/industrial/voyage_replay.cpp` 经真实输入走完住宅、公交、地铁、高铁、港城 A1、客机去程、海外接驳车往返、驾驶返航、货轮装船、W1 往返、高铁和公交回家。去程爬升 1261.87 米、巡航 10800 米、进近 1431.19 米，返程驾驶巡航、渡船及回家后均执行保存和加载。另启进程读取主档及五个中途快照。回家时检查位 15，收据 1 条，600000 分，合格 1 次，10 XP。
- `tests/underground.cpp:119–164` 用新建步行档重构六个旧工业布局，逐一校验加载、迁移、重写和重读。外层 v1、v2 由 planet.world_save 覆盖。这里没有抽查用户的私人历史存档。
- 末轮 8 vCPU、54750392320 字节物理内存，GCC 14.2、SDL3 dummy、Mesa llvmpipe LLVM 20.1.2，Vulkan API 1.4.318。七个回放使用验证层，validation.log 为 0 字节，未记录 Vulkan 错误或警告。编译仍有两条旧 OpenSpace 相关 GCC 警告。M7 图形测试含重启用时 117.19 秒。主回放 mean_wall_ms 为 4926.737，frame_ms 中位 677.916，首帧 23674.7 ms，last_gpu_ms 为 258.525。子进程峰值 RSS 2598468 KiB，设备本地分配峰值 298337108 字节。软件渲染、首次上传、跳时和捕获均计入，无法推断 GTX 1050 Ti 的交互帧率。

### 15.4　模型与画面

三张参考图均在建模前用 image_gen 生成，位于 `build/reference-sheets/m7/`，同名 txt 留存提示词。01、02、05 对照 airport_terminal_airliner_ref.png，03、04 对照 airliner_cabin_and_cockpit_ref.png，06、07 对照 harbor_port_ferry_and_ship_ref.png，08 对照已验收的 M6 回家回执。参考图不参与运行时绘制。

按 aviation.log 的 Global meshes 统计，客机模型按展开构件合计 **1964780** 个三角形。计算为机身和舱门 332180、两组涡扇各 31040、闪光灯 288、三组起落架各 13524、内装 93024、144 张座椅各 9620、驾驶台 51356。屏幕动态面片另计。视角、舱门、闪光时序和收放状态决定实际提交。HBA 和 ALP 主体及跑道分别为 176228、181244，共用廊桥 13428、机坪与机库 88304。港区码头 85736，单台岸桥连吊具和索具 52092，单箱 468，C1 船体及上层建筑 52628，W1 渡轮 229904，单侧栈桥 5654。船体数不含独立堆箱与码头系缆。

所有 PNG 均为 1280×720 运行时原图。逐张自检并请独立评审按相同参照复核。分数属于主观判断，依序为构图 /3、照明 /3、材质 /3、细节 /1。初版指首次完整八图的 m7.aEPgLN。末轮按文件序号列出，实际回放先到海外再驾驶返航，所以图片 05 和 04 分别对应日志帧 3 和 4（从 0 编号）。

| build/m7-previews/ 文件 | 可见三角形 | 末轮分项 | 初版 → 末轮 | 复核 |
|---|---:|---|---|---|
| 01_airport_terminal_and_jetbridge.png | 2628744 | 2.5 / 2 / 2 / 1 | 6.5 → 7.5 | 廊桥、地勤、涡扇与塔台可辨，牵引车接触阴影偏浅。 |
| 02_airliner_takeoff_runway.png | 2376288 | 3 / 2 / 2 / 0.5 | 5.5 → 7.5 | 机身与楼群分离，跑道边草地细节偏软。 |
| 03_airliner_cabin_high_altitude.png | 1395260 | 2.5 / 2 / 2 / 1 | 7 → 7.5 | 舷窗内衬斜纹消除，顶灯偏亮，头枕变化少。 |
| 04_pilot_cockpit_approach.png | 1723796 | 2.5 / 2 / 2 / 1 | 6 → 7.5 | 跑道视线贯通，仪表数字完整，岸线色带已清除。 |
| 05_overseas_city_airport_arrival.png | 1072612 | 3 / 2 / 1.5 / 1 | 5 → 7.5 | 站名移至雨棚前缘，过街线及接驳车可见，立面反射较均一。 |
| 06_harbor_container_port_sts_ship.png | 687928 | 2.5 / 2 / 2 / 1 | 4.5 → 7.5 | 缆绳、岸桥和船舶水线连续，反射较宽。 |
| 07_passenger_ferry_water_crossing.png | 1060092 | 2.5 / 2 / 2 / 1 | 5.5 → 7.5 | 舷梯落在甲板，尾流连续，泡沫偏软，客舱玻璃偏暗。 |
| 08_pilot_payout_and_m1_regression.png | 2148478 | 3 / 2.5 / 2 / 1 | 8.5 → 8.5 | 6000.00 元收据、路线、余额和 B1 回家画面清晰。 |

八图末轮均分 7.625。第七轮引入铁路远景的水平海面，与波浪相交，导致 04、06、07 退步。末轮只由港区地面及波浪负责相应区域，车站和货场沿用铁路模型。三张恢复后的图片均与第六轮的正常水面图逐字节相同。静帧检查未覆盖长时间运动时的闪烁和所有视点。

### 15.5　能力计数

| 范围 | 已登记 | 已实现生成 | 已进入运行时 | 可进入 | 可交互 | 可完成任务 | 已通过测试 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 建筑 | 17 | 17 | 17 | 17 | 11 | 9 | 11 |
| 行业 | 7 | 7 | 7 | 7 | 5 | 5 | 5 |
| 职业 | 10 | 10 | 10 | 10 | 10 | 10 | 10 |
| 交通方式 | 10 | 10 | 10 | 8 | 8 | 7 | 7 |

沿用第 14.5 节的工业路线计数。机场航站楼和客运栈桥各算一种，栈桥按可步行登船计，候船房与海关办公楼未计入可进入建筑。航空与海运继续归入交通运输业。飞行员为第十个独立职业。新增客机、渡轮和货轮三种交通，前两种在端到端回放中完成行程。C1 有提单与装卸测试，未算作可登乘交通或玩家驾驶任务，机场巴士归入公交。

## 16　M8 完整工业文明与长期运行

北京时间 2026-12-19。M7 检查点为本地 main 的 `9f0ef9e4d5ba4223255788ebe665cd9541dfa6ce887c3f562c26d31aad7caef1`。只提交已验收的 M7。M8 留在工作区，未推送。

### 16.1　M0–M8 核算

| 阶段 | 已验证的交付 | 本轮复核 |
|---|---|---|
| M0 | 423 项历史基线及架构审计 | 与原始 JUnit 按用例名逐项比较，420 项通过和 3 项失败均未变化 |
| M1 | 住宅、公交、自动化车间、机器人操作与计件账本 | 新增 8/8，外加原有 planet.world_save 通过 |
| M2 | 六层园区、冲压与装配线、仓库、机加和食品厂 | 新增 6/6，含 128 种子园区检查 |
| M3 | 17 种矿产、地下占用与洞穴、矿井、科研楼和 B1–B5 | 新增 5/5，含旧工业子段迁移 |
| M4 | 8 类电源、供电与市政容量、产业链和两项技术工单 | 新增 4/4 |
| M5 | 9.6 km 见方工业城、B1–B3、地铁、F1 与高铁站 | 新增 4/4 |
| M6 | 港城、G101、K201、F2、预取及途中读档 | 新增 4/4 |
| M7 | HBA 与 ALP、飞机、码头、渡轮、海运及飞行员 | 新增 4/4 |
| M8 | 113 种原型、16 行业、三城贸易、五级精度、五项新职业 | 新增 4/4。目标机性能待验 |

本轮新增用例指相对 M0 的 39 项。加上历史存档用例，工业路线常用回归集为 **40/40**。累计能力按两种口径列出，避免把工厂配方、建筑外壳和可玩地点混为一项。

| 范围 | 已登记 | 已实现生成 | 已进入运行时 | 可进入 | 可交互 | 可完成任务 | 已通过测试 |
|---|---:|---:|---:|---:|---:|---:|---:|
| M8 建筑原型库 | 113 | 113 | 105 | 1 | 1 | 1 | 113 |
| 工业路线设施（续第 15.5 节） | 24 | 24 | 24 | 18 | 12 | 10 | 12 |
| 16 个生产行业 | 16 | 16 | 16 | 6 | 4 | 4 | 16 |
| 计件职业 | 15 | 15 | 15 | 15 | 15 | 15 | 15 |
| 交通方式（沿用第 15.5 节，含两项有驾驶操作的作业车辆） | 12 | 12 | 12 | 8 | 10 | 9 | 9 |

- 原型库的测试列是结构及功能生成验证。工业城与港城实测 105 种不同地上方案被地块引用。8 种地下原型仅生成和测试，旧版地铁与科研楼不充作其部署证明。普通近景只实例化建筑外壳、窗格、出入口、屋顶构件和竖向设施。七处重点模型中只计洁净室可进并能在室内交单。街边取件、签收或工地围挡旁检查不算进楼。历史设施列继续按独立可玩路线验收，两行建筑有交集，不能相加。
- 生产行业按 16 类清单重新划分。可到场行业是采矿、能源、机械、汽车、食品及自动化，其中机械和食品未单列生产工单。研究、运输服务、快递和施工不与运输装备制造等混计。测试列覆盖配方实际产出，未声称每个行业都有实体可入工厂。
- 叉车、货车采用第三人称跟车和受限作业路线，没有新增可在驾驶室内行走的交通方式。街边行人和车内人物是角色资产实例，不代表逐个模拟的常住人口。滨水街景中的接驳巴士仅做沿街展示，不能作为额外可乘线路。

### 16.2　复现与操作

```bash
build/release/omg_runtime --planet --play --study industrial-city --city-quality high --world-save /tmp/omg-m8.world
build/release/omg_runtime --settlement study-industrial-city --play --city-quality low --world-save /tmp/omg-m8.world
# 自动路线使用新槽
run=$(mktemp -d)
build/release/omg_runtime --planet --play --study industrial-city --headless --validation --size 1280x720 \
  --world-save "$run/replay.world" --city-quality high --civilization-replay --frames 8 \
  --capture-sequence "$run/seq" --profile "$run/showcase.csv"
```

按第 14 节从工业城乘 G101 抵达港城。出闸后沿站前道路向东，到站区局部坐标约 (300,77) 后向北。滨水区原点位于站区 (300,180)，HUD 按街道 X、进深 Y 显示米数。Tab 查看货运图，空格切换分区俯瞰，Enter 查看签收单或账本。H 休息至 20:00，L 至次日或下一次 07:15。休息逐拍推进，不发工资。F5 保存，F2 恢复。

| 职业 | 领取位置 | 验收路径 | 每个合格单元的基价 |
|---|---|---|---:|
| ConstructionWorker 建筑工人 | (304,11) | 同一工段依次查钢筋、锚固、支撑、跨段，X 依次为 304、311、317、324 | 180.00 |
| AutomationEngineer 自动化工程师 | (183,20) | 从 (186,14) 进洁净室，四个工位 Y 为 20、25、30、35，完成隔离、调零、运行与比对 | 500.00 |
| ForkliftOperator 叉车司机 | (195.25,24) | 驾驶到 Y=27 举托盘，送至 Y=37，核验 12 号位 | 50.00 |
| TruckDriver 货车司机 | (211,−4) | 领取前 F 选货类，装车封签后向西行驶 210 米，在医院卸货签收 | 300.00 / 1200.00 / 3000.00 |
| Courier 快递员 | (0,10) | 医院扫码核址，步行至 (55,10) 学院交件、签收 | 20.00 |

按 E 领取、R 准备、F 测量或装载、E 执行、F 检查、E 签收。车辆用 W/S 沿作业通道前进或倒车。O 设置或排除偏差，拒收后返回第三点再按 F，沿用原实例。J 暂停或继续，X 放弃。未完单不直接切换。岗位以位置、操作顺序、车辆里程及偏差判定，校准和签收是模拟检查。货车按固定路线的货类预报价，无自由绕行计费。玩家工单不重复计入后台大宗贸易。

### 16.3　实现与长期验证

- **建筑**　`engine/architecture/archetypes.{hpp,cpp}` 定义体量、框架与屋面、围护、房间、机电管线和设备占位。住宅 14、商业 12、教育 10、医疗 7、公共服务 8、科研 10、工业 10、能源 10、物流 8、交通 10、市政 6、地下 8。去除名称、颜色与尺寸后，113 个体量/结构/屋顶/开间组合和 113 个有序设备三元组各自唯一。房间和管线按功能共享规则，验证服务接入及空间约束。128 个种子共生成 14,464 份方案，逐份逆序重建，检查地块、占位、门和走道。测试覆盖生成层，不推断多层寻路或真实管流。`engine/world/harbor.cpp`、`game/industrial/streetscape.cpp`、`district.cpp`、`global_view.cpp` 将地块分区映射至带缓存的近景外壳，港城七处重点模型另走手工参数化细节。
- **产业与区域**　`engine/industry/civilization.cpp:14–154,295–431`。九种区域配置包括广州综合、深圳研发、东莞制造、佛山工业、珠海沿海、资源矿业、港口重工、农业镇、科研教育。三座活跃市场分别采用矿业、港口和科研教育配置，各自四个强项影响产量。工业城承担采矿、能源、钢铁、建材、机械、汽车与轨道装备。港城承担炼油、化塑橡胶、食品冷链、纺织、造纸和造船。海外城承担芯片电子、自动化、医药与器械、回收污水和航空制造。运输装备合并为一行业。其余六配置通过参数测试，未再生成六座城市。
- **贸易**　24 种产品以吨当量核算。每 120 拍推进一次区域时钟，每 10 个模拟分钟轮换生产顺序。每品每城库容 24 吨，港区保留 12 吨钢供手动 C1。复用 M4 市场、供电与物料账户以及 M6/M7 运单，8 条合同在发出时锁价。货物出库转在途，仓满保持在途，结算按发到城对记现金。F2 回载芯片和橡胶，C1 运钢、塑料及机器人，A1 运芯片、器械及冷链品。定班合同按班图和航时汇总，未新增八组实体列车或飞机。三城库存、已售、在途、交货、生产消耗与净收支可反算核对。
- **精度**　`engine/world/fidelity.{hpp,cpp}`、`game/industrial/voyage.cpp`。正向静止、无帧压的 High 档以 50、300、2000、20000 米为边界，五级批次为 1、2、5、15、60 拍。改变视向、速度、帧时会改变有效距离，50 米内优先保留细节。物流调度作用于自主返库和船运，在交接、产业交换及公开步进结束前结清。其余车辆继续复用原有班图与时钟。日常单拍以精确模拟为主，休息与快进可以跨拍批处理。没有复制远近两套库存。Low / Medium / High 初始范围 680 / 1160 / 1750 米，滨水阴影半径 58 / 92 / 152 米，普通立面新网格每帧限 24 / 48 / 96 MiB。此上限不涵盖角色、重点模型或整个 Vulkan 分配。交互模式才依据帧时调整，自动回放固定档位便于比较。
- **长期运行**　`tests/civilization.cpp` 运行 8.81458 个模拟日，16 行业均产出，31,759 批，NPC 售出 19,596 吨当量。F2/C1/A1 分别交付 2,526 / 47 / 453 吨。公交 B2、B3 和地铁合计 38,816 个运行区段、1,377,078 人次区段。每次区域更新重算电力分配。保存中途贸易行、重新载入，经历 2,759 次切换及 378,090 次续算，最终与连续逐步运行完全一致。贸易对象固定 1,776 字节。测试进程第 1 日与结束时峰值均为 84,448 KiB。该观察不能证明无限期运行无泄漏，也不代表连续多天的图形进程压力测试。
- **职业与存档**　`engine/employment/{tasks,waterfront}.*`、`engine/persistence/{industrial_state,industrial_codec}.hpp`、`world_save.cpp:223,291–294`。保留 OMG-WORLD-3，工业子段升为 industrial-city/8，追加完整职业进度、地区账、运单、车辆行程、货类及偏差。旧版外层 1/2 走原迁移。工业 /1–/7 用重建行布局和校验码验证，仍要求匹配同一生成布局。结算继续使用整数分、基点乘数、半值远离零及三元结算键。15 个职业独立记录 0/20/100/300/800/1500/3000/5000 门槛和考试。测试合计 300 份回执、21,040,000 分。全部岗位在共享合同层对照有无等待、两次拒收与十次重复提交。部分前 19 次用共享验收构建履历。另测 100 件一批只计一次 150.00、十批 1.2 倍计 1800.00、19→20 跨存档升级、8 小时闲置、六种断供和快进 4,344 拍。300 份回执不能视作 300 次全图形走单。
- **实际路线**　`game/industrial/civic_replay.cpp` 用步行、乘车与操作输入往返，工地、洁净室、叉车、货车、快递依次结算。暂停返工、叉车载托、货车途中、雨后街道、回家账本均做存读档相等检查。首次入区五级访问掩码为 31。新槽总额依次 0、0、180、680、1050、1050、1050、1050 元，休息和乘车不生薪。第 08 图中只有这五个岗位实付，前十个履历为零。

### 16.4　全库回归与消毒器

在本地打包代码，构建、测试与渲染全部由按需启停的 Colab CPU High-RAM 执行。Ubuntu 24.04、8 vCPU、54,750,392,320 字节内存、GCC 14.2、Ninja、SDL3 3.2.8 dummy、Mesa llvmpipe（LLVM 20.1.2，256 位）、Vulkan 1.4.318。最终 Release 上传包 SHA-256 为 `f21b8b0a5978dab8a22e9e208dd950d9a3e5df7617ee970c2f01abfb84feb9a4`，779 个文件与本地逐文件比对一致。文档和构建目录不在包内。

`build/colab-cache/run_m8_burst.sh` 使用 `trap '/root/.local/bin/colab stop -s omg-build || true' EXIT`。`quick` 用于视觉迭代，`asan` 用于独立消毒器验证，`full` 构建全库并依次运行三个互斥分区。每次结束查询会话，最终 `/root/.local/bin/colab sessions` 返回 `No active sessions found on server.`。完整脚本含 PCH、依赖恢复、JUnit 及日志回传，主要命令如下。

```bash
cmake --preset release -DCMAKE_CXX_COMPILER=g++-14 -DOMG_GRAPHICS_TESTS=ON -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG -include /content/common.hpp"
cmake --build --preset release -j8 -- -k 0
export SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy OMG_PROFILE_FRAMES=40
ctest --preset release --no-tests=error -j8 --output-on-failure -LE gpu --output-junit /content/my-game/evidence/cpu.xml
ctest --preset release --no-tests=error -j8 --output-on-failure -L gpu -R '^runtime\.(industrial_commute|m[2-8]_)' --output-junit /content/my-game/evidence/industrial.xml
ctest --preset release --no-tests=error -j8 --output-on-failure -L gpu -E '^runtime\.(industrial_commute|m[2-8]_)' --output-junit /content/my-game/evidence/historic.xml

cmake --preset asan -DCMAKE_CXX_COMPILER=g++-14 -DCMAKE_CXX_FLAGS_DEBUG="-O1 -g0 -fno-pie" -DCMAKE_EXE_LINKER_FLAGS="-no-pie"
export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
cmake --build --preset asan -j8 --target omg_civilization omg_aviation_tests omg_hsr_tests omg_transit_tests omg_energy_tests omg_underground_tests omg_campus_tests omg_industrial_tests omg_world_save_tests omg_archetypes_tests omg_civilization_tests omg_careers_tests -- -k 0
ctest --test-dir build/asan -j4 --no-tests=error --output-on-failure -R '^(architecture\.|industrial\.|industry\.|economy\.|employment\.|energy\.|transport\.|geology\.|underground\.|civilization\.|planet\.world_save)' --output-junit /content/my-game/evidence/asan.xml
```

| 运行范围 | 总数 | 通过 | 失败 | 跳过 | 测试墙钟秒 |
|---|---:|---:|---:|---:|---:|
| Release 非 gpu | 436 | 433 | 3 | 0 | 703.16 |
| Release 工业图形 M1–M8 | 8 | 8 | 0 | 0 | 714.90 |
| Release 其他图形 | 18 | 18 | 0 | 0 | 1792.08 |
| **Release 去重全库** | **462** | **459** | **3** | **0** | **3210.14** |
| ASan + UBSan 独立选测 | 36 | 36 | 0 | 0 | 225.44 |

- M8 四项均通过。`architecture.archetypes_100_12cats`、`civilization.sectors_16_multicity_trade`、`employment.all_15_piecework_matrix` 和 `runtime.m8_full_civilization` 分别对应 `tests/archetypes.cpp`、`civilization.cpp`、`careers.cpp` 和 `civilization_walk.py`。最后一项 232.49 秒，包含主回放及同槽 Low、High 分档测试。图形总计 26/26。`full.log` 记录 96 次核心与同步验证请求。`validation.log` 为空，未见 Vulkan 验证警告、错误或 VUID。
- Release 的失败退出码已保留。与 `build/colab-cache/m0.GKbdAg/evidence/ctest.xml` 对照，原有 423 项同名且结果不变，新增 39 项通过。仍失败的是 `CityMorphology.FrontagesKeepFullConflictAndSightEnvelopeClear`、`HomeSession.StreetAndExposedSoilBothReachTheHillsideDoor` 和 `HomeSession.CrossTheOpenDoorAndWalkAroundTheShelfToAWindow`。未观察到新增失败。
- `build/colab-cache/m8.jDHoJG/evidence/` 保存最终 Release 的日志、JUnit、CSV 与图像。`m8.eFjIdN/evidence/` 保存消毒器日志与 JUnit。消毒器覆盖 32 项相关单测及 4 项 civilization 命令行测试，无 ASan、泄漏或 UBSan 报告。该轮之后仅修改了 `game/industrial/{civic_view,civic_models,institutions}.cpp` 三个未链接到这些测试的图形文件。最终 Release 覆盖这些文件，消毒器没有覆盖 Vulkan 运行时。
- 调试期间一次连接中断后增加保活并完整重跑，早期消毒器漏构建命令行程序的问题也已补建重测。汇总仅使用完整轮次，未用不同轮次的单项成功结果拼接通过率。

### 16.5　参考图、实机画面与网格

先用 image_gen 生成并检查 `build/reference-sheets/m8/civic_hospital_school_fire_ref.png` 和 `build/reference-sheets/m8/heavy_steel_shipyard_cleanroom_ref.png`，同名 .txt 记录提示词。参考图指导体量、立面凹凸、动线、材质和尺度，实机图来自 Vulkan 离屏回放。按 MengTo 高模、模块建筑、金属、纹理、室内和评分流程，逐图对照两张参考及前轮画面。重点调整了医院雨棚与门窗纵深、学院入口和消防车库的辨识度、工地与干船坞层次、洁净室机位、人物比例、夜间局部照明与湿路反射。

以下为 `build/m8-previews/` 最终 1280×720 PNG。独立复评分依次为构图 /3、光照 /3、材质 /3、细节 /1。地图及账本按信息层次、对比度、界面表面与清晰度评估。分数是主观观感，图像与局限一并保留。最低 7.5，均分 8.4375。

| 文件 | 四项分 | 总分 /10 | 可见三角形 | 逐图检查 |
|---|---|---:|---:|---|
| `01_civilization_3city_specialization_map.png` | 3 / 2.5 / 2.5 / 1 | 9 | 2,555,404 | 三城与运输关系可辨，示意图的点线旁注偏小 |
| `02_civic_hospital_school_fire_district.png` | 2.5 / 2 / 2 / 1 | 7.5 | 4,213,476 | 急诊、学院、消防、救护车与行人同框，仍有重复窗格和立面拼缝 |
| `03_heavy_steel_shipyard_construction.png` | 2.5 / 2.5 / 2 / 1 | 8 | 2,406,624 | 塔吊、钢构与船坞层次清楚，硬地偏空、混凝土过干净 |
| `04_cleanroom_automation_and_forklift.png` | 3 / 2 / 2.5 / 1 | 8.5 | 1,319,512 | 玻璃、机械臂、操作屏与叉车完整，顶棚偏亮，阴影反差强 |
| `05_freight_truck_and_courier_delivery.png` | 3 / 2.5 / 2 / 1 | 8.5 | 2,755,420 | 可见货车玻璃和签收信息，锈迹分布有重复 |
| `06_night_city_and_transit_lighting.png` | 2.5 / 2.5 / 2 / 1 | 8 | 3,032,640 | 夜间灯光勾勒巴士和消防站，远处工业区较暗 |
| `07_post_rain_wet_industrial_street.png` | 3 / 2.5 / 2.5 / 1 | 9 | 4,846,652 | 水膜打散实时镜像，路缘干湿过渡较硬 |
| `08_all_15_careers_ledger_and_m1_regression.png` | 3 / 2.5 / 2.5 / 1 | 9 | 2,148,478 | B1、15 个职业、五笔收入与 1050.00 元可核，Enter 提示较紧 |

`build/colab-cache/` 各轮子目录的 `evidence/` 保留原图。下表按 01–08 排列，观察者和机位变化会影响跨轮差值。

| 目录 | 01 | 02 | 03 | 04 | 05 | 06 | 07 | 08 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| m8.NpcpKC | 8 | 4.5 | 5 | 4.5 | 5 | 5 | 5.5 | 8 |
| m8.NIgObO | 8.5 | 5.5 | 7 | 7.5 | 7 | 6.5 | 7.5 | 9 |
| m8.alfldL | 9 | 6.5 | 7 | 8 | 7.5 | 7.5 | 7.5 | 8.5 |
| m8.OlIhpP | 9 | 6.5 | 7.5 | 7.5 | 8 | 7.5 | 8 | 9 |
| m8.PbEAOi | 8.5 | 6.5 | 7.5 | 7.5 | 8 | 7.5 | 7.5 | 8.5 |
| m8.gaDbKK 机位复查 | — | — | — | — | — | — | — | — |
| m8.jDHoJG | 9 | 7.5 | 8 | 8.5 | 8.5 | 8 | 9 | 9 |

`showcase.log` 的 `Civic meshes` 统计 17 组网格共 **3,185,524** 个三角形。医院 62,902，学院 65,642，消防站 196,078，钢厂 217,980，干船坞 194,810，工地 237,632，洁净室 86,184，岛台 16,716，叉车 60,796，货车 168,410，消防车 27,040，救护车 21,640，码头 146,798，滨水步道 1,049,916，停车区 14,628，人物 403,512，街道 214,840。这是局部资产统计。逐帧可见量还受其他资产、实例化、镜像和剔除影响，阴影另计。

### 16.6　性能与待验边界

同一场景存档、相同视角、1280×720、开启验证。`low.csv` 和 `high.csv` 各 40 帧，热样本仅排除第一帧。按 `frame_ms` 升序取第 ceil(p × N) 个值，平均 FPS 为 1000 除以平均帧时。样本少，P99 即最大值。`showcase.csv` 的 8 帧还包含跨城输入、存读档、休息快进和场景切换，不能用于推断连续行走帧率。

| 样本 | P50 毫秒 | P95 毫秒 | P99 毫秒 | 平均 FPS | 进程峰值 RSS（KiB） |
|---|---:|---:|---:|---:|---:|
| Low 全 40 帧 | 1572.07 | 1655.84 | 18253.40 | 0.494 | 3,402,232 |
| Low 热 39 帧 | 1572.07 | 1655.84 | 2711.39 | 0.623 | 同进程 |
| High 全 40 帧 | 1956.85 | 2044.51 | 18276.10 | 0.417 | 3,539,716 |
| High 热 39 帧 | 1956.85 | 2044.51 | 3081.99 | 0.502 | 同进程 |
| High 8 幅回放 | 1663.48 | 21184.70 | 21184.70 | 0.227 | 3,571,764 |

| 同槽指标 | Low | High |
|---|---:|---:|
| 每帧绘制调用 / 活跃模型提交 | 901 / 61 | 1305 / 61 |
| 可见 / 阴影三角形 | 4,822,832 / 3,202,678 | 4,846,652 / 5,464,468 |
| 街区流送首帧毫秒 | 3.386 | 13.696 |
| 街区流送热帧 P50 / P95 毫秒 | 0.141 / 0.170 | 0.255 / 0.329 |
| 首帧新增立面字节 | 2,253,120 | 9,509,064 |
| 网格上传首帧 / 后续最大毫秒 | 168.008 / 0 | 214.258 / 0 |
| device_local_bytes 峰值 | 772,339,288 | 839,480,400 |

`active_entities` 统计滨水视图可见模型提交，排除镜像副本，不计全城后台 NPC。`stream_ms` 覆盖 CPU 地块筛选、普通外壳缓存填充与提交，不含完整磁盘和 GPU 等待。八帧主回放绘制调用 439–1551 次，七帧滨水模型提交 61–233 个，最后回到 B1。设备本地分配峰值 842,453,464 字节。软件设备上的分配计数不能代表独立显卡显存占用。

**CachyOS + NVIDIA GTX 1050 Ti 4GB 原生测试未验证**。本次只能确认软件 Vulkan 路径，llvmpipe 未达交互帧率。Low 降低了远景、上传和阴影负担，湿路近景仍提交超过 480 万可见三角形。真机验收应先复测相同存档、持续行走和冷启动，再测显存峰值与长时间切区，重点检查步道绿化实例化、反射及阴影开销。雨后帧验证滨水街道清晨时段的水膜、镜像和光照，尚未将积水量接入全城连续降雨与蒸发。中档有预算参数和单测，未作独立帧时采样。
