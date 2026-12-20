# OMG 载具控制器

**交付边界**　Stage 1–3 已在 [omg_physics](../engine/physics/vehicle_controller.hpp) 落地，Stage 4A 已实现[车模与高刷呈现](../game/vehicles/vehicle_presentation.hpp)。Stage 4B 与脚本运行时仍是设计草案。[现有 2.5D 原型](../game/vehicles/vehicles.hpp) 保持原样，正式驾驶接入留在 Stage 4B。

## 四阶段总体数据流（含规划）

沿用 [PHYSICS §1](PHYSICS.md) 的单一写入者原则。每辆载具的位姿仅由 `VehicleSystem` 托管的 `rigid::World` 动态刚体写入；模组脚本、AI 驾驶或输入设备只能通过步前输入或命令缓冲提出意图，渲染、相机、仪表盘前端与存档只读已提交快照。

```text
设备输入 / AI / Luau 钩子（ModifyVehicleInput）→ 按 tick 锁存 VehicleInput
  ├─ 步前  消费模组命令缓冲（调校、冲量、挂接、上下车准入 CanEnterVehicle）
  ├─ 固定步（纯 C++，60 Hz，零堆分配）
  │    ├─ 预查 StaticView 覆盖（车轮射线/球扫 + 车身扫掠），缺块整步冻结回滚
  │    ├─ 悬架弹簧-阻尼 + 防倾杆 → 轮胎纵/侧向力 + 气动/涉水外力 → 偏心冲量试算
  │    ├─ 推进 rigid::World，同步生成不可变 LocalGrid 快照
  │    └─ 与 CharacterCoupling 协调落座绑定、门扇 DoorLeaf 与舱内行走
  ├─ 步后  发布碰撞/打滑/状态快照 → Luau 事后事件（OnVehicleCollision 等）
  └─ 高刷渲染帧  previous / current 按 alpha 插值 → 车轮动画、追尾/驾驶舱相机、CEF 仪表屏
```

## Stage 1　地面轮式物理内核（已实现）

### 所有权、输入与事务

在 [vehicle_spec.hpp](../engine/physics/vehicle_spec.hpp) 中用 SI 单位和弧度定义车型。车身局部 +X 向前、+Y 向左、+Z 向上。挂点、座位、门轴和三个命名挂点相对于车身盒中心，生成位姿相对于质心。轮组按左、右成对，最多 8 轮。电轿车、燃油 SUV 和六轮货车共用求解器。规格在生成、改轮或换传动系统时经 `validate` 校验。惯量按盒体和质心偏移的平行轴项计算。

[VehicleSystem](../engine/physics/vehicle_controller.hpp) 独占车辆成员管理与所借 `rigid::World` 的推进权。世界寿命覆盖系统，外部不能销毁或替换其底盘。其他动态物体可以由同一世界模拟。每个系统步只调用一次世界积分，当前支持一个刚体子步，固定步长不超过 1/60 秒。底盘持续参与接触和 CCD，关闭自动睡眠。

1. 步间用 `VehicleCommandBuffer::push` 加入 `Spawn / Destroy / VehicleInput / TuneWheel / DrivetrainSpec / ApplyImpulse`。调用 `consume` 后从原命令读取状态，生成成功从 `target` 取回句柄。只消费 queued 项，重试不重复施加冲量。输入先拒绝非有限值，再限幅。跨域、过期和野句柄返回 staleHandle。读取不存在的快照会抛异常。
2. 在 `step` 内按当前位置求 `Gravity::at`。纯函数 `ForceModule` 提供世界系质心力和力矩。预检整个底盘和最长悬架的运动包络，每轮独立对同一份 `StaticView` 投射射线。天气携带可选的物体与三角形特征抓地系数回调，默认干路系数 1。
3. 轮胎解写入试算页，返回含本步重力的线速度与角速度。世界只对其他物体另算重力，对全部物体统一做阻尼、刚体碰撞与 CCD。任何预检、射线或世界积分遇到 Pending，整步不发布并折叠世界和车辆两组插值帧。外部冲量保留到首次成功提交，等待时间不补算。步间生成、销毁及调校已经生效，不属于物理步回滚范围。
4. `previous/current` 是所有者线程只读借用，下一步或销毁前复制给消费者。位置在双精度下插值，方向做最短弧 slerp，轮角用连续累计弧度，挡位、灯与接触状态取离散快照。尚未提供跨线程租约。

### 接触方程与低速约束

[vehicle_tire.cpp](../engine/physics/vehicle_tire.cpp) 在世界空间取接触点，用相对质心的力臂求解。单位方向 n 的有效逆质量为 `1/m + (r×n)ᵀ I⁻¹ (r×n)`。偏心冲量同时改变线动量和角动量。世界内部使用可迁移 LocalFrame。

- 射线距离减半径得到悬架长度 L。弹簧预载按标准重力均分，支撑力为 `m·9.81/N + k(L₀−L)`，外加同轴左右压缩差乘防倾刚度的反向力对。压缩与回弹分别选阻尼 c，后向欧拉柔度为 `1/[dt(c+k·dt)]`。压缩端通过单边法向冲量限位，初始超程按步消除 15%，不会移动底盘位置修正穿透。
- 动态轮速满足 `Iω' = Iω + T·dt − R·Jx − Jbrake`。先求制动粘着与滑动分支，纵向与横向刷毛柔度按速度、载荷及滑移变化，合冲量投影到 `‖(Jx,Jy)‖ ≤ μJn`。速度低于 0.6 m/s 时柔度为零。交替正反顺序执行最多 64 轮接触求解。Stage 2 加入了成对扫掠后的收敛检查。
- 施加制动时还会尝试静态平衡。将六维反力方程分块消元，要求满秩、正支撑、密封摩擦力范围、每轮附着圆与制动容量同时可行，自由轮须能交换全部自转动量。只有全部自由度都被静止接触约束时才采用静态解。冰坡抓地不足会继续滑动，碰撞仍由世界求解。
- `μ = μ材质·(1−0.34湿度)·(1−0.61积雪)·(1−0.86结冰)`。转角上限随 `1/(1+(v/v₀)²)` 衰减，回正单独限速。ABS/TCS 结合可用牵引扭矩和前步滑移调制。相对风按纵向、横向分解，阻力与速度平方成正比。
- 电驱单速，松油门回收在低速淡出。燃油动力线性插值扭矩曲线，相邻挡位要求非重叠升降挡阈值并留 0.32 秒间隔。反向请求在车速高于 0.35 m/s 时先制动。

### Stage 1 候选 dfa8896 的实测

Windows x64，MSVC 14.52，Intel Core i7-6800K。独立乱序种子 25183，三个测试程序共 19 项。日志 `build/v1-qa-dfa8896.log`。

| 场景 | 结果 |
|---|---|
| 10⁷ m、向心重力、64 m 分块，600 步 | 行驶 219.204 m，最大横偏 0.315 mm，车高偏差 0.829 mm |
| B2 星球高速，真实地形与桥面流送 | 行驶 425.377 m，含河桥 377.667 m，跨 1 个桥面页缝，2,146 步四轮有支承，最大车高偏差 19.53 mm |
| 平地和 12° 坡，稳定后旋转局部帧再驻车 600 步 | 位移、线速度、角速度均为 0，冰坡失稳反例通过 |
| 缺块 600 步，4 档插值，含待处理冲量 | 无漂移，复挂首步与未中断对照一致 |
| 20 m/s 满刹，干、湿、雪、冰 | 25.36 / 38.39 / 64.67 / 175.81 m |
| 湿路 22 m/s 满刹转向，45 步 | ABS 关/开横移 0.041 / 0.916 m，左前轮 0 / 39.28 rad/s |
| 17 m/s 转向，第 38 步 | 防倾刚度 0 → 35 kN/m，车身左轴竖向分量 0.0641 → 0.0219 |
| 15 m/s 斜撞固定护栏 | 第 39 步平面速度 (−6.33, −3.86) m/s，另测 250 kg 动态箱双向动量交换 |
| 10,000 次槽位复用、490 步重复输入 | 旧句柄无复活，同构建重放摘要 5522036976442773665 |

### 验证与复现

Release 星球综合集逐名对照 B2 的 264 项，加 19 项 VehicleKernel 和旧 xiangzhou.vehicles，常规与乱序各 284/284。另测旧版 xiangzhou.vehicle_stream 和 walkable.payload 通过。MSVC ASan 在 19 项载具和 90 项物理上通过 109/109。证据为 `build/v1-{ship,random,san-final}.log`。第一次增量编译中旧分配测试对象与新命令状态枚举不一致，导致拒收输入。重新编译全部载具翻译单元后，Release 和 ASan 分配测试都通过。复现时建议使用干净构建目录。

基准在 10 个静态分块、20,480 个起伏地形三角面的 BVH 上运行。每轮新建世界，预热 600 步，记录后续 3,000 步。计时覆盖命令录入、消费、整个世界步进和一次中点快照采样。16 车时间是全部车辆合计。每轮最短行驶距离 652.34 m。

| 轮次 | 车辆数 | p50 µs | p95 µs | max µs | PMR / 全局 new |
|---|---:|---:|---:|---:|---:|
| 1 | 1 | 38.7 | 60.4 | 242.1 | 0 / 0 |
| 2 | 1 | 51.7 | 118.1 | 369.2 | 0 / 0 |
| 3 | 1 | 38.5 | 57.3 | 465.6 | 0 / 0 |
| 1 | 16 | 661.4 | 1750.7 | 2616.5 | 0 / 0 |
| 2 | 16 | 657.1 | 1748.7 | 2680.2 | 0 / 0 |
| 3 | 16 | 781.4 | 1828.2 | 3181.3 | 0 / 0 |

Release 单车三轮均达到 p95 ≤ 250 µs，最大值仍会超过 250 µs。汇总与 18,000 行样本分别在 `build/v1-final-summary.csv` 和 `build/v1-final-samples.csv`。Release 不提供调试 CRT 钩子，另以 /MDd 运行同负载，独立三轮单车 p95 为 182.0、192.3、97.7 µs，单车和 16 车的 PMR、全局 new 和 CRT 探针均为零，见 `build/v1-crt-isolated-summary.csv`。首次 /MDd 与 ASan、回归并发时有一轮 p95 达 253.3 µs，保留在 `build/v1-crt-final-summary.csv`，未计入 Release 数据。

### Stage 1 基线复现命令（c8ed694）

在已配置 Vulkan SDK、SDL3、GLM、PNG 和 GoogleTest 的 MSVC x64 开发者 PowerShell 中运行。实测使用仓库现有的 `build/dx12` Release 构建目录。无需图形窗口、联网或新增关卡。

```powershell
cmake --build build/dx12 --target omg_vehicle_tests omg_vehicle_highway_tests omg_vehicle_allocation_tests omg_vehicle_bench
ctest --test-dir build/dx12 -R '^VehicleKernel\.' --no-tests=error --output-on-failure
./build/dx12/omg_vehicle_bench.exe build/v1-final-summary.csv build/v1-final-samples.csv

# 先按同一配置生成下列测试对应的可执行文件。包括 B2 同名 264 项和旧车辆原型测试。
$set = '^(VehicleKernel\.|Physics|Character|ContinentalHighways\.|HomeStreet\.CachedDrawTracksARealDoorAfterTheInteriorIsReleased$|InteriorMotion\.|Planet(AllInteriors|Character|CityGen|Glazing|HighwayRuntime|InteriorGen|Nature|Streaming|Terrain)\.|diffusion\.nature$|gltf_character$|xiangzhou\.(character|profile|vehicles)$)'
ctest --test-dir build/dx12 -N -R $set
ctest --test-dir build/dx12 --no-tests=error -j 4 -R $set --output-on-failure
ctest --test-dir build/dx12 --no-tests=error -j 4 -R $set --output-on-failure --schedule-random --schedule-random-seed 25183
```

MSVC ASan 使用本地 GoogleTest 源码同参数构建，避免与未插桩版本的 `annotate_optional` 配置冲突。示例中的依赖路径对应实测机器。

```powershell
$opts = @('-G','Ninja','-DCMAKE_BUILD_TYPE=Release','-DCMAKE_CXX_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /Zi /fsanitize=address','-DCMAKE_EXE_LINKER_FLAGS=/DEBUG /INCREMENTAL:NO')
cmake -S build/deps/googletest-1.17.0 -B build/v1-gtest @opts -Dgtest_force_shared_crt=ON -DBUILD_GMOCK=OFF "-DCMAKE_INSTALL_PREFIX=$pwd/build/v1-san-deps"
cmake --build build/v1-gtest --target install
cmake -S . -B build/v1-asan @opts "-DPython3_EXECUTABLE=$pwd/build/python/python.exe" "-DCMAKE_PREFIX_PATH=$pwd/build/v1-san-deps;$pwd/build/deps/Release"
cmake --build build/v1-asan --target omg_vehicle_highway_tests omg_vehicle_tests omg_vehicle_allocation_tests omg_physics_tests omg_rigid_tests omg_island_tests omg_streaming_tests
ctest --test-dir build/v1-asan --no-tests=error -j 2 -R '^(VehicleKernel|Physics)' --output-on-failure

# 单独以调试 CRT 检查分配，保持迭代器级别与已有 Release 依赖相容。
cmake -S . -B build/char-crt -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDebugDLL '-DCMAKE_CXX_FLAGS_RELEASE=/O2 /Ob2 /DNDEBUG /D_ITERATOR_DEBUG_LEVEL=0' "-DPython3_EXECUTABLE=$pwd/build/python/python.exe" "-DCMAKE_PREFIX_PATH=$pwd/build/deps/Release"
cmake --build build/char-crt --target omg_vehicle_bench
./build/char-crt/omg_vehicle_bench.exe build/v1-crt-isolated-summary.csv build/v1-crt-isolated-samples.csv
```

### 使用边界

- 本阶段只有引擎库、自动测试和基准。未接入玩家驾驶、座舱、车辆渲染、脚本或存档。实际高速验证使用星球生成的流送数据和碰撞三角面。
- 底盘为单个动态盒。悬架采用每轮一条射线。Stage 2 用胎宽计算轮胎排水体积与涉水阻力。地面轮胎没有有限宽接触斑或动态支承车轮。轮胎仅与静态三角面交换力，底盘与其他刚体之间有双向碰撞。尖锐台阶、离地后高速再接触、其他轴距与任意改装参数仍需单独标定。
- 传动模型采用驱动轮平均转速与等分扭矩，未模拟差速锁、离合器热状态或电池充电。防抱死与牵引控制系数只按本阶段载具标定。
- 单一活动世界沿用 512 m 局部范围。零分配统计覆盖稳定行驶与预分配输入命令，生成、销毁、配置插件、静态烘焙和场景装载在步间进行。未测试跨编译器位级一致性、Linux 或 TSan。

## Stage 2　环境水体、多轴底盘与水面推进（已实现）

### API 和边界

[水样协议](../engine/physics/water_query.hpp) 从角色模块抽出。角色与载具共用同一份 `WaterResult = variant<Dry, Submerged, Pending>` 和外部响应校验。查询参数为双精度世界点、局部向上方向及世界已提交的 tick。湿样本包含水体 ID、三维水面点、法线、沿 up 的水深、浸没比例、世界流速和密度。水面点携带绝对高程。河床、桥面及岸坡由同一份 `StaticView` 直接提供几何，不要求角色回调提供第二份床面高度。载具按自身几何从深度积分，不能套用角色身高对应的浸没比例。

```cpp
using namespace omg::physics;
namespace v = omg::physics::vehicle;
// Keep the callback alive for the call. Bind once, outside the hot loop.
rigid::Status stepFleet(v::VehicleSystem &fleet, const rigid::Gravity &gravity,
                        const rigid::StaticView &view, v::RoadWeather weather,
                        const WaterQuery &water) {
    return fleet.step(gravity, view, weather, water);
}
```

原三参数入口仍表示无水环境，不发起水样查询。回调和外力模块都须保持纯函数语义，允许失败后用同一 tick 重试。车轮沿用本步悬架射线结果，探针命中、轮胎受力和水阻共享同一行程。船只使用同一个刚体世界和命令、快照、插值接口，轮数为零，跳过轮式传动和胎力解算。纯水面预设未安装陆地轮组，离水后喷泵无推力。

- 试算先按实际姿态转换进气口、排水体积元、车轮最低点和喷泵位置。各车先独立试算，所有车辆和刚体一起提交。任一点 Pending 均返回 `waitingForCoverage`，折叠车辆及世界插值，保留待处理冲量和重启命令，不累积淹没时间。
- `VehicleSnapshot::waterDepth` 是各探针中的最大浸深。每轮另有 `waterDepth`。`submergence` 是排开体积占配置总排量的比例。`intakeDepth / exposure / fault / restart / thrust` 分别报告进气浸深、连续淹没秒数、锁存故障、最近一步的重启结果和有符号喷泵推力。
- 持续超过规格水深后，燃油动力进入 `EngineFault::flooded`，电驱进入 `isolated`。使用双精度固定步时钟累计，比较时按规格精度舍入。燃油 SUV 默认以进气口以上 4 cm、持续 0.18 s 为限，电轿车为 42 cm、0.45 s。故障切断发动机与喷泵输出，保留制动、惯性、被动舵力及水流。水位退去后须发送 `commands.push(handle, v::RestartEngine{})`，由 `consume` 锁存。下一次成功提交才报告 `restarted` 或 `submerged`。后者表示进气口仍有水，需再发命令。

### 浮力与阻力

[vehicle_medium.cpp](../engine/physics/vehicle_medium.cpp) 中每个车身最多 12 个等效体积元，预设用 8 个。设局部上向为 `u = −g/|g|`，浸深 h，采样半径 R，`q = min(1, h/(2R))`。以球缺积分得到体积分数 `q²(3−2q)`，湿体积中心相对球心沿 u 的偏移为 `−3R(1−q)²/(3−2q)`。轮胎按半径和胎宽形成的直立圆柱计算弓形截面及其形心。每个湿体积 V 在自身浮心产生 `−ρVg` 和 `r × F`。浮力先改变底盘的试算动量，轮胎解算器再求法向载荷和摩擦圆。

相对速度取 `v + ω × r − flow`。各轴二次阻力以 `K = ρ CdA |v_rel| / 2` 线性化，再按体积元的质量份额隐式积分。另有低速横漂、升沉与惯量加权的角阻尼。船体纵向阻力小于横向，喷泵按进水截面控制推力，舵叶按局部横向相对水速产生二次阻力。两栖车在车轮触地时按浸没比例与喷泵进水量分配驱动需求，换向先制动。浮航时允许逆流换向，喷泵、挡位和倒车灯同一步改变。

### 预设与测量结果

| 预设 | 质量 | 轮组与推进 |
|---|---:|---|
| `cityBus()` | 12 t | 三轴 6×4，前轴转向，后双桥均分扭矩 |
| `heavyTruck8x4()` | 18 t | 四轴 8×4，前双轴按到后桥组中心的距离比缩放转角，后双桥驱动 |
| `utilityBoat()` | 1.6 t | 无轮，3.2 m³ 额定排量，8 kN 喷泵 |
| `amphibiousSuv()` | 2.15 t | 四驱、增高进气口、6.7 kN 喷泵 |

多轴车按设计质心对称分配静载，压缩量按各轮实际支承独立求解。同初速 20 m/s，表格每格为制动距离 m / 侧滑时横向加速度 m/s²。转向测试用巡航控制逐渐缩小转弯半径，带载轮达到摩擦圆且侧偏角超过 0.01 rad，连续 6 步后记录质心实测横加速度均值。该值是本工况下的失稳判据，不是通用极限。

| 车型 | 干 | 湿 | 雪 | 冰 |
|---|---:|---:|---:|---:|
| 电轿车 | 25.36 / 9.11 | 38.39 / 6.23 | 64.67 / 3.68 | 175.81 / 1.27 |
| SUV | 25.18 / 8.89 | 38.14 / 6.20 | 64.19 / 3.65 | 173.84 / 1.22 |
| 公交 | 24.98 / 8.21 | 37.79 / 5.49 | 63.61 / 3.03 | 172.67 / 0.77 |
| 重卡 | 24.98 / 8.08 | 37.84 / 5.78 | 63.85 / 3.41 | 174.75 / 1.06 |

- 公交与重卡在 12° 坡各稳定 300 步后拉手刹保持 600 步，位姿、线速度和角速度零漂移。坡起 180 步分别前进 14.89 / 10.70 m。两车通过 +6% 至 −6% 抛物线坡顶。B2 河桥长 377.67 m，含两端引道各行驶 425.41 / 425.58 m，跨一处分页，2,057 / 2,062 步全轮有支承，最大车高偏差 62.35 / 66.22 mm。
- 电轿车初速 9 m/s，油门 18%，40 步后，干地与 0.18 / 0.45 / 0.86 m 水深对应车速 9.19 / 7.20 / 4.70 / 2.58 m/s，总轮载约 16.19 / 15.51 / 10.73 / 0 kN。深水横流 2.8 m/s 时，4 秒内顺流偏移超过 4 m。
- 静水倾斜投放 600 步，船只与两栖车浸没比例收敛到 50.0% / 44.9%。最后 60 步速度及角速度均低于 0.001 m/s 和 0.001 rad/s。全油门航速 12.319 / 3.670 m/s。左右舵 130 步横移分别为 ±1.741 / ±0.561 m。半径 10⁷ m 的球面海洋上，以倾斜重力轴与原点对照航行 83.62 m，最大位置误差 0.487 mm。
- SUV 与船只分别轮换 13 / 10 个采样点注入 Pending。各冻结 600 步，恢复后逐步对比无中断对照的状态摘要。另测后车缺块全车队回滚、淹没第 59 与 60 步之间冻结 600 步、已熄火冻结及显式重启。

### Stage 2 的验证与边界

候选 `891bb2b` 的同机测量。Release 和 /MDd 分别对 6 种负载做 3 轮，每轮预热 600 步并采样 3,000 步，各有 54,000 条原始样本。下表按轮次排列，车队耗时为全部车辆之和。与 Stage 1 相同，计时含命令录入和消费、物理世界步进及插值。20,480 三角面起伏地形使用静态 BVH。混合负载在一个世界内同时推进涉水电轿车、船只和 8×4 重卡。

| 工况 | 每步查询 | p50 µs | p95 µs | 最大 µs |
|---|---:|---:|---:|---:|
| 电轿车干地 | 0 | 19.3 / 18.1 / 17.9 | 36.1 / 31.5 / 25.7 | 215.4 / 196.6 / 146.3 |
| 16 辆干地合计 | 0 | 306.5 / 304.2 / 320.1 | 537.1 / 681.2 / 771.5 | 1390.8 / 1597.7 / 1543.0 |
| 电轿车涉水 | 13 | 21.7 / 22.2 / 22.1 | 38.3 / 61.9 / 36.3 | 138.1 / 336.2 / 418.3 |
| 船只 | 10 | 2.9 / 3.1 / 2.9 | 4.1 / 5.6 / 3.4 | 43.1 / 166.9 / 26.7 |
| 8×4 重卡涉水 | 17 | 44.5 / 44.9 / 44.5 | 100.3 / 125.2 / 102.0 | 302.0 / 410.1 / 786.0 |
| 混合三车合计 | 40 | 68.4 / 69.0 / 69.5 | 88.8 / 107.1 / 146.9 | 292.7 / 457.3 / 480.3 |

所有 Release 工况的 PMR、全局 new 均为 0。独立 /MDd 用分配正对照验证钩子生效，三种探针在全部工况也是 0。Release 不提供 Debug CRT 钩子。原始记录为 `build/v2-final-{summary,samples}.csv` 与 `build/v2-crt-{summary,samples}.csv`，已按采样明细回算各轮 p50、p95、最大值与查询总数。

初测时重卡第三轮 p95 达到 250.5 µs，记录保留在 `build/v2-before-solver-final-summary.csv`。轮胎求解现在按正反顺序成对迭代。当一次正反扫掠中所有轮三轴冲量增量的平方和不超过 `(10⁻⁹ · m · 9.81 · dt / 轮数)²` 时结束，最坏仍保留 64 轮。优化后单车最高 p95 为 125.2 µs，个别单步仍可超过 250 µs。收敛条件改变了浮点尾数，同构建可重复，跨提交的位摘要会改变。独立测试使用顺序种子 26835 和 54321 复验，三组摘要均一致。新轮式摘要为 4926966664553169876，缺块恢复对照的 SUV 和船只分别为 546940938497741282 与 2656989573706667116。

Windows x64，MSVC 14.52。Release 常规和乱序各 301/301，逐名保留原有 284 项，新增 17 项 VehicleMedium。MSVC ASan 126/126，包含 90 项物理、19 项 VehicleKernel 和 17 项 VehicleMedium。独立审查已复核计时、两栖换向、迭代停止条件。日志为 `build/v2-fast-{normal,random,asan}.log` 与 `build/v2-qa-891bb2b.log`。

### Stage 2 复现（Windows x64）

依赖安装和 MSVC 环境同上。以现有 Release、同参数 ASan GoogleTest 及 /MDd 构建目录为例。涉及头文件 ABI 变更时应一并重编所有载具调用方。星球回归按测试名与 Stage 1 名单比对。

```powershell
$targets = 'omg_vehicle_tests','omg_vehicle_medium_tests','omg_vehicle_allocation_tests','omg_vehicle_highway_tests'
cmake --build build/dx12 --target @targets omg_vehicle_bench
ctest --test-dir build/dx12 -R '^(VehicleMedium|VehicleKernel)\.' --no-tests=error --output-on-failure

# 复用已构建的星球综合测试目标
$set = '^(VehicleMedium\.|VehicleKernel\.|Physics|Character|ContinentalHighways\.|HomeStreet\.CachedDrawTracksARealDoorAfterTheInteriorIsReleased$|InteriorMotion\.|Planet(AllInteriors|Character|CityGen|Glazing|HighwayRuntime|InteriorGen|Nature|Streaming|Terrain)\.|diffusion\.nature$|gltf_character$|xiangzhou\.(character|profile|vehicles)$)'
ctest --test-dir build/dx12 -N -R $set
ctest --test-dir build/dx12 -j 4 -R $set --no-tests=error --output-on-failure
ctest --test-dir build/dx12 -j 4 -R $set --no-tests=error --output-on-failure --schedule-random --schedule-random-seed 26835

cmake --build build/v1-asan --target @targets omg_physics_tests omg_rigid_tests omg_island_tests omg_streaming_tests
ctest --test-dir build/v1-asan -j 2 -R '^(VehicleMedium|VehicleKernel|Physics)' --no-tests=error --output-on-failure
cmake --build build/char-crt --target omg_vehicle_bench
./build/dx12/omg_vehicle_bench.exe build/v2-final-summary.csv build/v2-final-samples.csv
./build/char-crt/omg_vehicle_bench.exe build/v2-crt-summary.csv build/v2-crt-samples.csv
```

水面测试使用由引擎测试夹具提供的水柱、横流与球面海洋，未在可玩关卡注册驾驶或船只。实桥测试直接使用星球 B2 生成、分块与 BVH。排水体积是有限个等效球缺与轮胎圆柱的合计，不模拟破损舱进水、自由液面、波浪拍击或空化。多轴均载采用弹簧预载与真实接触求解，未实现液压主动调平或逐轮精确阿克曼几何。轨道牵引、飞行器以及 `engine/transport` 业务适配仍为后续设计。

## Stage 3　乘员、行走舱室与世界交互（已实现）

### 步序、所有权与事件

[VehicleSystem](../engine/physics/vehicle_controller.hpp) 与刚体世界共用一条所有者线程。先配置世界容量和时间步，再构造系统。登记的角色地址在退座、离舱、取消或系统销毁之前必须稳定。系统拒绝销毁仍有乘员的载具。每帧提交给 `pedestrians(span)` 的附近行人由调用方持有，角色离开范围或释放前更新借用。

1. 步间调用 `board`、`exit` 或 `drive`。座位 0 接受该乘员的驾驶输入，其他座位无驾驶权限。模拟所有者仍可通过 `setInput` 与命令队列输入 AI 或测试指令。纯 C++ `VehicleHooks` 借用上下文和可选函数指针。准入回调接收句柄、角色 ID 和座位索引。`modifyInput` 每次从原始锁存值开始处理，拒步重试可能再次调用，回调须无副作用。
2. 车外行人用 `walkOutside` 测试车身过去一帧的扫掠区和所有打开的门叶。车身推力自动排入试算，返回的 `pushes` 中只有非车辆请求交由调用方继续处理。每辆车单步合计预算 1,200 N × dt，按接触点传递力矩。失败即丢弃本轮角色冲量，显式 `ApplyImpulse` 命令保留至首次成功提交。
3. 先试算扶正、门角和舱内角色副本，再求解轮胎、流体与刚体。地形或水体 Pending 时整批折叠前后帧，门角、座位、舱室和角色不前进。刚体提交后才复查最终交接、绑定乘员和发布事件。
4. `events()` 返回至下一步前有效的只读 span。按成功交接和翻车标记变化分别产生 `BoardEvent`、`DisembarkEvent`、`RolloverEvent`。[刚体世界](../engine/physics/rigid_world.hpp) 按需记录离散求解和连续碰撞的正法向冲量。单车按对方 ID 与流送来源聚合，报告冲量加权点、首个法向（本车朝对方）、求解前接触点相对速度（本车减对方）及总法向冲量。持续支承可连续多步有事件。流送静态面使用区块 object ID。容量上界为每车最多 8 次座位交接和 1 次翻车变化，另加每条刚体冲量行至多两条事件。

### 车门与安全落脚

[乘员状态机](../engine/physics/vehicle_occupant.cpp) 按座位执行 `Outside → OpeningToBoard → Seated → OpeningToExit → Outside`。同侧前后门互斥至关回，异侧可并发。门板和独立把手绕铰链扫过静态三角面、刚体部件和已登记行人的胶囊。优先试全角，受限时试最小角，均不可用则拒绝。默认角度为 1.18 / 0.93 rad，角速度 2.8 rad/s。下车按首选门、其余门依次检查，缺块不当空地。铰链点速度超过默认 1.5 m/s 拒绝交接。

落脚使用角色自己的站姿胶囊、沿重力方向探地及可站坡度。落脚时包含本车碰撞，只在从落点穿过已开启门洞的通行扫掠中排除本车。交接帧按刚体提交后的位姿与速度再次检查，突入的障碍可取消交接，保持原乘坐关系。若新位置需要额外覆盖，暂缓交接，下步由覆盖预检处理。成功下车继承限幅的切向接触点速度。座椅与车门挂点以车身盒中心定义，角色依旧由 `CharacterCoupling` 写入。落座禁止重复步行积分。

### 移动舱与翻车扶正

[CabinSpec](../engine/physics/vehicle_spec.hpp) 以质心为原点。公交、货车和船只生成地板、后端踏步、侧壁或栏板，封闭车厢另有顶板。生成时一次烘焙舱内静态 BVH。每车最多 8 个行走槽。步后从刚体位姿、速度及相邻步的线速度和角速度差分构造 `snapshot.grid`。角色按当前已发布网格的非惯性重力在舱内积分一次。高刷采样使用双精度平移、旋转球插值以及同一时刻的门角与网格。

- `enterCabin` 在有支承和净空的门槛切换两帧角色坐标，扣除平移速度与 ω × r。`walkCabin` 给下一步提交行走意图，返回上次已提交的舱内结果。
- `leaveCabin(handle, person, view)` 另查世界侧站立净空和允许下台阶高度内的静态或刚体支承。被挡、无地面或 Pending 时继续留舱。`transferFromCabin` 仅供外部已有接管方的门槛坐标交接，调用方承担对接面安全检查。两条路径均使用同一不可变网格转换前后帧并加回接触点速度。
- [翻车检测](../engine/physics/vehicle_righting.cpp) 要求车身上轴与重力反向点积小于 0.25，速度不超过 0.65 m/s、角速度不超过 0.55 rad/s，持续 0.5 s。显式 `RequestRighting` 检查静态支承、各轮落点、抬升覆盖和包含滚转弧的保守包围盒。重力补偿和高度 PD 先抬车，再按最短弧误差、世界惯量与角速度施加力矩，接近正立后下降。由世界执行积分和碰撞。

### 验收与限制

代码候选 `c53de11`，Windows x64、MSVC 14.52，60 Hz。固定步入座使用经过扫掠检查的交接点，肢体上下车动画留到 Stage 4。

| 测试 | 实测 |
|---|---|
| 1,000 次上下车 | 375 次首选、500 次改门、125 次留座，错误落脚 0。覆盖左右墙、双墙、斜坡、桥边、护栏、活动箱体和无障碍路面 |
| 额外边界 | 同侧双门互斥、门弧立柱、行人和末帧冲入的箱体，乘员与驾驶权限，10,000 次旧句柄拒绝 |
| 车外推力 | 600 次冻结后与无推力对照的速度和角速度完全相同。连续重复请求也受同一步总预算约束 |
| 公交、船只各 1,000 次移动门槛坐标交接 | 球面坐标 10⁷ m，最大位置误差 3.56 × 10⁻¹⁵ m，速度误差 4.77 × 10⁻⁷ m/s |
| 舱内原地 600 步 | 加速、转弯、制动中公交漂移 0.00614 mm，船只 0 mm。另测地形、水体各冻结 600 步，舱内位置与时钟不前进 |
| 轿车、SUV 扶正 | 分别 174、175 步，质心峰值 1.357、1.572 m，完成后四轮有载且可重新加速。未翻、过快、低顶、夹墙、缺块均有独立结果 |
| 冲量交叉检查 | 固定护栏、动态箱体、静态三角墙与求解器报告逐项对照。偏心车顶箱另测 120 步承重，检查总冲量接近重量 × 2 秒 |

移动门槛往返按同一已发布帧进入和离开，测量的是坐标变换的连续性。另以穿过踏步、沿过道行走、贴侧壁和离舱支承探测验证行走路径。普通下车检查离散刚体步前和步末的环境，门扇本身是几何扫掠约束，不产生铰链反作用力。高速外物在单个固定步内完全穿过门扇又离开的情况不在此保证内。舱内固定几何不模拟随车滑动的散货或乘客拥挤。扶正只处理有合适静态地面和完整空间的情况，保守包围盒可能拒绝狭窄位置。未接入可玩星球、脚本 VM、外部动画或车机界面。

### Stage 3 验证与微基准

逐名核对 Stage 2 星球综合名单的 301 项，新增 19 项 `VehicleCoupling.*`。常规 320/320（144.63 s），乱序种子 27933 同样 320/320（130.26 s）。另用种子 33757 独立乱序验证全部 55 项载具测试。MSVC AddressSanitizer 覆盖全部载具、物理与角色测试 239/239（395.09 s）。证据在 `build/v3-{ship,random,asan}.log` 和 `build/v3-qa-c53de11.log`。

[微基准](../tools/vehicle_workload.hpp) 每轮预热 600 步，再记录 3,000 步。表内各列均按三轮运行顺序排列，数值为每个固定步的墙钟时间。联合工况在 20,480 个静态三角形上同时运行一辆公交与一辆电轿车，分别执行舱内往返和驾驶位上下车。偏心放在轿车车顶的 24 kg 箱体持续向事件页写入实际支承冲量。每轮采样期完成 29 次入座、28 次离座、3,000 次箱体接触，乘客累计步行 156.15 m。运动中进出舱由上表独立验证。

| 工况 | 每步水样数 | p50 µs | p95 µs | 最大 µs |
|---|---:|---:|---:|---:|
| 电轿车干地 | 0 | 17.9 / 18.1 / 18.1 | 22.3 / 49.9 / 23.5 | 62.1 / 167.0 / 54.1 |
| 16 辆干地合计 | 0 | 300.5 / 290.2 / 287.3 | 796.8 / 783.2 / 765.4 | 1505.2 / 1735.7 / 1273.4 |
| 电轿车涉水 | 13 | 21.7 / 21.7 / 21.7 | 26.8 / 26.9 / 35.6 | 65.6 / 145.4 / 117.8 |
| 船只 | 10 | 3.3 / 3.3 / 3.3 | 3.4 / 9.5 / 6.3 | 12.0 / 88.1 / 37.0 |
| 8×4 重卡涉水 | 17 | 44.2 / 44.3 / 44.4 | 48.9 / 48.3 / 49.1 | 90.0 / 117.3 / 173.0 |
| 混合三车合计 | 40 | 69.1 / 70.1 / 69.4 | 81.3 / 198.0 / 144.9 | 162.9 / 459.6 / 391.5 |
| 公交舱内 + 轿车门 + 车顶箱 | 0 | 85.6 / 85.0 / 86.7 | 148.9 / 124.4 / 161.4 | 499.6 / 354.2 / 435.6 |

七组 Release 与调试 CRT 分别复算 63,000 条样本。PMR 和全局 new 在两种构建中均为 0，额外的 /MDd 分配钩子也为 0。联合场景选定字段的三轮重放摘要在两种构建中均为 `9067199595036198749`。Release 单车最高 p95 为 49.9 µs，低于 250 µs 门槛。相对 Stage 2 的历史 16 车干地合计，p50 范围从 304.2–320.1 降至 287.3–300.5 µs，p95 从 537.1–771.5 升至 765.4–796.8 µs。两次采样未做同进程交错对照，不据此推断车队尾延迟变动原因。

### Stage 3 复现

沿用 Stage 1 配置的 Release、ASan 和调试 CRT 目录，以及 Stage 2 的综合测试名单。ASan 使用与工具链匹配的 GoogleTest。仅在 Windows x64 上执行。

```powershell
$targets = 'omg_vehicle_tests','omg_vehicle_medium_tests','omg_vehicle_allocation_tests','omg_vehicle_highway_tests','omg_vehicle_coupling_tests'
$core = 'omg_physics_tests','omg_rigid_tests','omg_island_tests','omg_streaming_tests','omg_character_tests','omg_locomotion_tests','omg_coupling_tests','omg_presentation_tests'
cmake --build build/dx12 --target @targets @core omg_vehicle_bench omg_xiangzhou_vehicles_tests omg_walkable_payload_tests omg_home_tests omg_planet_city_tests omg_planet_character_tests
$set = '^(VehicleCoupling\.|VehicleMedium\.|VehicleKernel\.|Physics|Character|ContinentalHighways\.|HomeStreet\.CachedDrawTracksARealDoorAfterTheInteriorIsReleased$|InteriorMotion\.|Planet(AllInteriors|Character|CityGen|Glazing|HighwayRuntime|InteriorGen|Nature|Streaming|Terrain)\.|diffusion\.nature$|gltf_character$|xiangzhou\.(character|profile|vehicles)$)'
ctest --test-dir build/dx12 -j 4 -R $set --no-tests=error --output-on-failure
ctest --test-dir build/dx12 -j 4 -R $set --no-tests=error --output-on-failure --schedule-random --schedule-random-seed 27933
cmake --build build/v1-asan --target @targets @core
ctest --test-dir build/v1-asan -j 2 -R '^(VehicleMedium|VehicleCoupling|Character|VehicleKernel|Physics)' --no-tests=error --output-on-failure
cmake --build build/char-crt --target omg_vehicle_bench
./build/dx12/omg_vehicle_bench.exe build/v3-final-summary.csv build/v3-final-samples.csv
./build/char-crt/omg_vehicle_bench.exe build/v3-crt-summary.csv build/v3-crt-samples.csv
```

## Stage 4A　标准车模、驾驶舱与高刷呈现（引擎和离线管线已实现）

### 资产与替换

[三车资产及授权](../assets/vehicles/PROVENANCE.md) 使用原创 CC0 参数化网格。材质按 [Poly Haven 来源与校验和](../assets/textures/polyhaven/PROVENANCE.md) 解析。程序只打开本地文件。[导入器](../game/vehicles/vehicle_asset.cpp) 和角色共用 [GLB 二进制读取器](../engine/resources/glb_reader.hpp)，检查首部、JSON、内嵌 BIN、accessor 类型、字节范围、跨度和解码预算。解析阶段一次检查三角形、法切线、材质、层级、挂点和车型尺寸。无效文件报错，保留旧版本。

| 车型 | 物理预设 | 三角形 | 节点 | 不透明 / 玻璃 Draw |
|---|---|---:|---:|---:|
| [四门电轿车](../assets/vehicles/electric_sedan.glb) | `electricSedan()` | 31,370 | 60 | 102 / 7 |
| [四驱 SUV](../assets/vehicles/trail_suv.glb) | `trailSuv()` | 30,368 | 64 | 100 / 9 |
| [三轴城市公交](../assets/vehicles/city_bus.glb) | `cityBus()` | 53,944 | 77 | 146 / 3 |

**第三方替换步骤**

1. 在 DCC 中使用米和右手坐标。以车身碰撞盒中心为原点，OMG 前、左、上为 X、Y、Z，GLB 写入 `(x,z,-y)`。对齐对应预设的轮距、轴距、门铰链和骨盆，误差必须小于 5 mm。角度单位为弧度。把旋转和缩放应用到车轮、滚转节点和门的网格，枢轴保留局部平移。
2. 导出 glTF 2.0 Binary，选中场景只有一个单位变换根 `chassis`。采用唯一命名的刚性节点、三角形、密集 FLOAT POSITION/NORMAL/TANGENT、UV0（浮点或归一化无符号 8/16 位），支持无索引和 8/16/32 位索引。材质写出标准 metallic-roughness。扫描贴图使用下面的已注册同名配方和相对 URI。此导入配置不支持任意材质目录、远端贴图、骨骼蒙皮、稀疏车体、Draco 或必需扩展。
3. 由 `VehicleAsset::load(path, spec)` 取得共享只读包。可先在项目外准备同规格 GLB，再在帧边界调 `VehiclePresentation::reload(path)`，成功后重新按新 `cam_cockpit` 挂点构造相机。允许覆盖默认路径并显式重载，无文件监视线程。重载不需要编译 C++；旧帧已复制的 `Draw` 保持网格和贴图引用。重新运行烘焙脚本会覆盖默认三个 GLB，离线验证用 `--verify`。

| 语义 | 装配规则 |
|---|---|
| `chassis`、`interior`、`glass` | 分别含车体、舱内、固定风挡的真实图元。玻璃双面 BLEND，独立于不透明绘制 |
| `wheel_i` | 车身直系子节点，零基索引，静态中心为 `mount + axis × staticLength`。直系 `hub_i`、`caliper_i` 不滚转，`roll_i` 带轮辐并携带 `tire_i`、`disc_i` |
| `door_fl/fr/rl/rr` | 绕车身局部铰链旋转，分别携带 `glass_fl/fr/rl/rr`、内衬和把手。公交只用 `door_fr`、`door_rr` 对应右侧前门和中门 |
| `interior` 子树 | `steering_wheel` 绕局部 X 轴转动。`seat_driver`、`seat_passenger_1…` 的原点是坐姿骨盆。固定座椅、屏幕和相机不能挂在活动件下 |
| `cam_cockpit`、`cam_hood`、`cargo_socket` | 驾驶眼点、引擎盖观察点、载货点。当前视角只提供驾驶舱和追尾 |
| `screen_dash`、`screen_center` | 各自为单独一批、覆盖单位 UV 四角的发光面板。按节点索引取得矩阵与对应 Draw，后续由前端绑定动态图像 |
| `light_{head,brake,reverse,turn}_{l,r}` | 八个独立发光节点。转向信号可选左、右、双闪，已提交的仿真时钟每 0.4 s 切换相位 |

### 材质、渲染与内存

车漆材质命名为 `paint`，使用共享着色器的车漆标记 9、低粗糙度金属底层及介质清漆反射。`paint(linearRGB)` 可逐实例改色。车窗使用 `Material::Model::Glass` 与现有玻璃表面编码，实际反射和透明度随视角变化，不把 BLEND 透明度当成固定遮盖率。DX12 与 Vulkan 均支持星球反向深度的透明比较和禁止深度写入。反射视向在相机相对空间取 `-world`。

扫描材质 `interior_leather`、`interior_linen`、`interior_rug`、`steel`、`vehicle_rubber` 使用 `../textures/polyhaven/<材质名>/{albedo,normal,orm}.png`。颜色按 sRGB，法线按线性 +Y，线性 ORM 为 AO、粗糙度、金属度。钢材原图为 1024²，首次准备时在线性空间缩至 512² 并重新单位化法线。其余配方直接读取 512² 图片。各车型和实例共用同一组不可变纹理。新下载的橡胶单组含 mip 为 4,194,300 B。按车辆独立绑定全部五组计算，15 张 RGBA8 图片完整 mip 共 20,971,500 B，约 20 MiB，未计驱动对齐、几何、帧缓冲或未来动态屏幕。

### 帧契约

1. 物理步提交后调用 `presentation.update(previous, current, alpha, renderOrigin, mode)`，相对原点在 double 下相减再转为 float。矩阵与 Draw 空间在装配期分配，更新时借用现有网格。悬架长度为 `travel - compression`，车轮先随转向绕 Z 轴，再绕局部 Y 轴滚转。方向盘按转向轮平均角和 15:1 转向比绕局部 X 旋转。
2. 高刷相机直接消费同一个 `presentation.sample()`。驾驶舱滤波限制沿局部上轴的眼点滞后在 6 cm 内。追尾按速度调节距离与垂直 FOV（默认 57°–71°）。向后行驶且处于倒挡时平滑转向后视，手动输入优先。视角增量最后应用，物理步不消耗视角。追尾每帧向目标位置发射 12 cm 半径球扫，命中立即收臂，移开后阻尼伸长，Pending 回到锚点。
3. 在角色档案变化时创建 `SeatedDriver`，缓存 `seated` 片段的 45 骨调色板。按足舱高度调整长腿驾驶员的膝位，保持骨长和鞋底姿态。角色模型 +Y 前向转到载具 +X，骨盆贴合座位。驾驶位为空时 `driver()` 返回空。先提交 `draws().first(asset.opaqueCount)` 与其他不透明物体和驾驶员，再提交 `draws().subspan(asset.opaqueCount)` 的车窗。跨车排序、驾驶舱内自遮挡和 GPU 最终画面由 4B 验收。
4. `dashboard()` 和矩阵、Draw 均只读，借用至下一次更新或重载。显示 km/h、RPM、轮端机械功率（驱动轮限扭后扭矩乘轮速）、踏板百分比、ABS/TCS、驻车制动、涉水和故障、翻车扶正状态与视角。静止拉手刹显示 P，空挡显示 N，倒挡 R，电驱前进 D，燃油前进按实际挡位显示。P 为驻车提示。此阶段没有变速箱锁止棘爪或 CEF 运行时。

### 自动化验收

代码候选 `aafe6ea`。三款 GLB 在 Windows x64 完整读取本地 PNG，Khronos glTF Validator 2.0.0-dev.3.10 各 0 错误、0 警告。离线重烘逐字节相同，Poly Haven 共 42 组、126 张 PNG 通过校验。两端 RHI 编译通过，Vulkan 和 DX12 各校验 20 个 SPIR-V，另生成 21 个 DXIL（含发丝特化变体）。

| 车型 | 轮拱最小径向余量 | 头顶最小净空 | 鞋底最小净空 |
|---|---:|---:|---:|
| 电轿车 | 48.12 mm | 42.61 mm | 17.75 mm |
| SUV | 35.73 mm | 48.61 mm | 14.75 mm |
| 公交 | 19.10 mm | 924.11 mm | 14.75 mm |

轮拱测量使用满压缩、五个转向采样和实际轮胎顶点。坐姿测量使用默认档案和身高、性别参数均为 +10 的六种发型，以真实蒙皮包围高度与座舱顶棚、脚部地板三角面比较。上述为几何采样，不是全身与每个装饰件的连续碰撞保证。

相机在 10⁷ m 坐标系、0–35 m/s、窄巷、拱顶、桥墩与斜坡四类静态 BVH 中完成 1,000 次遮挡，球心最小净距 0.125056 m。60 Hz 物理配 120/240 Hz 视角更新，两种模式最大偏航误差 2.14 × 10⁻¹⁴ rad，悬架高频位移幅值比 0.111747。当前球扫只包含静态几何，动态遮挡与实车高速路线留给后续集成。

### Stage 4A 回归与帧成本

Windows x64 MSVC 14.52。以 Stage 3 的 320 项星球综合名单逐名比对，新增 13 项 `VehiclePresentation.*`。常规 333/333（141.78 s），乱序种子 31841 同样 333/333（120.91 s）。车辆、物理及角色 ASan 252/252（339.39 s）。独立复验用种子 41843 直接运行两个测试程序（12/12），另验证可复现 GLB 和 Khronos 报告。日志为 `build/v4a-{approved,approved-random,approved-asan,qa-aafe6ea}.log`。

早期并行回归中 `PendingRoadCover` 记录过 1 次分配，未能复现。保留原断言，单独连续复测 3 次和最终两轮综合测试均通过。调整门框和顶棚时，旧版本的二进制和重烘进行中的文件曾被挂点与字节一致性检查拒绝。最终固定模型版本并重编验证。

[帧基准](../tools/vehicle_render_workload.hpp) 以 60 Hz 驾驶员入座、起步及加速的轿车快照驱动 240 Hz 呈现，真实读取 GLB，使用带侧墙的静态三角面 BVH。每轮预热 600 帧，采样 3,000 帧，单独计时矩阵、灯光、仪表和相机球扫。分配探针同时覆盖物理步、上车与摘要。此表不包含 GPU 绘制、数据上传或整帧游戏耗时。

| Release 轮次 | p50 µs | p95 µs | 最大 µs | 遮挡帧 | 分配 |
|---|---:|---:|---:|---:|---:|
| 1 | 3.4 | 6.0 | 22.1 | 1,550 | 0 |
| 2 | 3.3 | 4.8 | 16.2 | 1,550 | 0 |
| 3 | 3.2 | 3.9 | 21.5 | 1,550 | 0 |

八组工况在 Release 和 /MDd 各输出 72,000 条样本。逐轮由明细复算分位值和遮挡次数。呈现的逐帧摘要三轮一致，汇总值为 `2623462824664238145`。两种构建均检查 PMR 与全局 new，/MDd 另启用调试 CRT 钩子，均为 0。原单车物理最高 p95 为 135.6 µs，低于 250 µs 门槛。公交舱内与轿车门联合工况三轮 p95 为 172.2 / 163.2 / 269.2 µs，高于 Stage 3 历史数据。该合计包含两车与角色，不能与单车或单帧呈现混算。

### Windows x64 复现

沿用 Stage 3 的构建目录和 MSVC 环境。Khronos 验证脚本第二个参数为本机已有的 `gltf-validator` npm 包目录，也可由 Node 常规模块路径解析。第一条脚本只在内存中重建并比对车型。

```powershell
python -B tools/bake_vehicle_assets.py --verify
python -B tools/fetch_polyhaven_assets.py --verify
node tools/validate_vehicle_assets.cjs build/gait-validator/package

$vehicle = 'omg_vehicle_tests','omg_vehicle_medium_tests','omg_vehicle_coupling_tests','omg_vehicle_highway_tests','omg_vehicle_allocation_tests','omg_vehicle_presentation_tests','omg_vehicle_render_allocations'
$core = 'omg_physics_tests','omg_rigid_tests','omg_island_tests','omg_streaming_tests','omg_character_tests','omg_locomotion_tests','omg_coupling_tests','omg_presentation_tests'
cmake --build build/dx12 --target @vehicle @core omg_rhi omg_vehicle_bench omg_gltf_character_tests omg_xiangzhou_vehicles_tests omg_walkable_payload_tests omg_home_tests omg_planet_city_tests omg_planet_character_tests
cmake --build build/vk --target omg_rhi
$set = '^(VehiclePresentation\.|VehicleCoupling\.|VehicleMedium\.|VehicleKernel\.|Physics|Character|ContinentalHighways\.|HomeStreet\.CachedDrawTracksARealDoorAfterTheInteriorIsReleased$|InteriorMotion\.|Planet(AllInteriors|Character|CityGen|Glazing|HighwayRuntime|InteriorGen|Nature|Streaming|Terrain)\.|diffusion\.nature$|gltf_character$|xiangzhou\.(character|profile|vehicles)$)'
ctest --test-dir build/dx12 -j 3 -R $set --no-tests=error --output-on-failure
ctest --test-dir build/dx12 -j 3 -R $set --no-tests=error --output-on-failure --schedule-random --schedule-random-seed 31841
cmake --build build/v1-asan --target @vehicle @core
ctest --test-dir build/v1-asan -j 2 -R '^(VehiclePresentation|VehicleMedium|VehicleCoupling|Character|VehicleKernel|Physics)' --no-tests=error --output-on-failure
cmake --build build/char-crt --target omg_vehicle_bench
./build/dx12/omg_vehicle_bench.exe build/v4a-final-summary.csv build/v4a-final-samples.csv
./build/char-crt/omg_vehicle_bench.exe build/v4a-crt-summary.csv build/v4a-crt-samples.csv
```

## Stage 4B（待实施）　星球驾驶与实机画面验收

将已加载车模及本地车队接入 `--planet --planet-play`，在真实城市、城际高速及桥隧切换驾驶与步行。使用相机给出的双精度眼点作为相对原点组装完整帧，检查透明排序、乘员遮挡、眼位、轮胎、车门和闪灯。驾驶动画、动态仪表内容、音效、可见性降频与 DX12 实机截屏均未在 4A 交付。原型入口本阶段保持不变。

## 暴露给模组平台的 API 与钩子（规划）

所有外部调用均通过版本化 `VehicleHandle` 与命令缓冲执行，详细隔离契约见 本地设计稿 `MODDING_PLATFORM.md`。

| 类别 | 名称 | 说明 |
|---|---|---|
| API | `vehicle.spawn(specId, pose)` / `vehicle.destroy(h)` | 按已注册 `VehicleSpec` 生成或销毁载具 |
| API | `vehicle.setInput(h, input)` | 接管油门/制动/转向/手刹（用于 AI 或自动驾驶） |
| API | `vehicle.tuneWheel(h, idx, cfg)` / `vehicle.setDrivetrain(h, cfg)` | 运行时动态改装悬架、轮胎或动力参数 |
| API | `vehicle.applyImpulse(h, impulse, worldPoint)` | 在下一个固定步向刚体施加偏心冲量 |
| API | `vehicle.getState(h)` | 读取只读快照（速度、姿态、转速、挡位、各轮压缩与滑移） |
| API | `vehicle.attachEntity(h, socket, entity)` | 在车身挂点上装配货箱、机械臂、传感器等实体 |
| 钩子 | `CanEnterVehicle` / `CanExitVehicle` | 拦截或放行上下车（权限、锁车、驾驶资质校验） |
| 钩子 | `ModifyVehicleInput` | 步前改写操控输入（辅助驾驶、漂移模式、限速） |
| 钩子 | `OnVehicleCollision` / `OnVehicleDamage` | 步后碰撞与损坏事件，可改写伤害结算 |
| 钩子 | `CalcVehicleCamera` | 高刷渲染帧覆盖或微调车载镜头 |

## 阶段验收门槛

| 阶段 | 量化门槛 |
|---|---|
| Stage 1 内核（已验收） | 60 Hz 固定步内堆分配 0；单车单步 p95 ≤ 250 µs；大坐标（10⁷ m）与跨区块缝直线行驶横偏 < 1 mm；缺块冻结 600 步零漂移、零速度累积，复挂后平滑恢复 |
| Stage 2 介质（已验收） | 涉水与浮力采样遇 `Pending` 严格冻结；干/湿/雪/冰四种路面制动距离与侧滑阈值符合单调物理预期 |
| Stage 3 耦合 | 1,000 次受阻环境上下车穿墙 0；行驶与转弯载具内 `LocalGrid` 进出 1,000 次脚锚误差 < 1 mm；C++ 策略回调、改装命令和过期句柄拒绝通过。Luau 接入另行验证 |
| Stage 4A 资产与呈现 | 三款 GLB 0 错误和警告，60 Hz 模拟配 120/240 Hz 视角额外等待 0 步，1,000 次静态遮挡穿墙 0，测量窗口内分配 0 |
| Stage 4B 星球接入（规划） | 高速、城市及桥隧实机驾驶，车机屏幕离线或离开视野后降帧，DX12 目视验收 |
