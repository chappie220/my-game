# OMG 载具控制器

**交付边界**　Stage 1–2 已在 [omg_physics](../engine/physics/vehicle_controller.hpp) 落地并通过 Windows x64 测试。Stage 3–4 与模组接口仍是设计草案。[现有 2.5D 原型](../game/vehicles/vehicles.hpp) 保持原样，正式驾驶接入留在 Stage 4。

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

## Stage 3（规划）　乘员状态机、`LocalGrid` 耦合与世界交互

- **落座模式（驾驶位 / 乘客位）**　上车请求先经 Luau 钩子 `CanEnterVehicle` 校验，联动 [DoorLeaf](../engine/physics/character_coupling.hpp) 车门动画后，将角色绑定至 `seat_*` 挂点并切换输入焦点至 `VehicleInput`。下车前沿车门外侧对 `StaticView` 做胶囊净空与地面落脚点探测，受阻时自动尝试备选车门或拒绝下车，杜绝卡墙或坠落。
- **舱内行走模式（`LocalGrid`）**　大型载具（公交、列车、船只、客机）在每个固定步提交后产出不可变的 [rigid::LocalGrid](../engine/physics/physics_space.hpp) 快照。未落座角色通过 `CharacterCoupling::enter(grid)` / `leave(grid)` 在行驶或旋转的舱内自由行走，并正确扣除/加回载具线速度与 `ω × r`。
- **碰撞与脱困**　车身与静态环境、其他动态刚体及角色通过 `rigid::World` 双向交换冲量；支持翻车姿态检测与受控扶正请求。

## Stage 4（规划）　高刷相机、动画与车内前端屏幕

- **相机**　支持第一人称驾驶舱视角（锚定 `cam_cockpit`，对高频悬架震动做低通滤波，本渲染帧直接响应鼠标偏航/俯仰）与第三人称追尾视角（速度感 FOV 与阻尼跟随、倒车视角切换、复用球扫防穿墙）。
- **视觉与音频驱动**　输出只读渲染快照：各轮压缩行程、前轮转向角、车轮滚转角、刹车/转向/倒车/大灯状态、发动机转速、负载与轮胎滑移比（供音效与烟尘粒子消费）。
- **车内 3D 屏幕**　支持将 CEF 离屏纹理 绑定到载具 glTF 模型的 `screen_dash` / `screen_center` 挂点，渲染实时液晶仪表盘、车载导航、双模浏览器或玩家自制车机应用。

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
| Stage 3 耦合 | 1,000 次受阻环境上下车穿墙 0；行驶与转弯载具内 `LocalGrid` 进出 1,000 次脚锚误差 < 1 mm；Luau 钩子拦截与改装命令 100% 生效且无野句柄崩溃 |
| Stage 4 呈现 | 60 Hz 模拟配 120/240 Hz 渲染零额外输入延迟；1,000 次高速遮挡切换追尾镜头穿墙 0；3D 车机屏幕离线/离开视野自动降帧不拖垮主帧率 |
