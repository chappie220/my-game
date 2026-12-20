# OMG 载具控制器

**交付边界**　Stage 1 已在 [omg_physics](../engine/physics/vehicle_controller.hpp) 落地并通过 Windows x64 测试。Stage 2–4 与模组接口仍是设计草案。[现有 2.5D 原型](../game/vehicles/vehicles.hpp) 保持原样，正式驾驶接入留在 Stage 4。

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
- 动态轮速满足 `Iω' = Iω + T·dt − R·Jx − Jbrake`。先求制动粘着与滑动分支，纵向与横向刷毛柔度按速度、载荷及滑移变化，合冲量投影到 `‖(Jx,Jy)‖ ≤ μJn`。速度低于 0.6 m/s 时柔度为零。交替正反顺序执行 64 轮小规模接触求解。
- 施加制动时还会尝试静态平衡。将六维反力方程分块消元，要求满秩、正支撑、密封摩擦力范围、每轮附着圆与制动容量同时可行，自由轮须能交换全部自转动量。只有全部自由度都被静止接触约束时才采用静态解。冰坡抓地不足会继续滑动，碰撞仍由世界求解。
- `μ = μ材质·(1−0.34湿度)·(1−0.61积雪)·(1−0.86结冰)`。转角上限随 `1/(1+(v/v₀)²)` 衰减，回正单独限速。ABS/TCS 结合可用牵引扭矩和前步滑移调制。相对风按纵向、横向分解，阻力与速度平方成正比。
- 电驱单速，松油门回收在低速淡出。燃油动力线性插值扭矩曲线，相邻挡位要求非重叠升降挡阈值并留 0.32 秒间隔。反向请求在车速高于 0.35 m/s 时先制动。

### 候选 dfa8896 的实测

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

### 复现命令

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
- 底盘为单个动态盒。悬架采用每轮一条射线，胎宽是规格元数据，没有有限宽接触斑或动态支承车轮。轮胎仅与静态三角面交换力，底盘与其他刚体之间有双向碰撞。尖锐台阶、离地后高速再接触、其他轴距与任意改装参数仍需单独标定。
- 传动模型采用驱动轮平均转速与等分扭矩，未模拟差速锁、离合器热状态或电池充电。防抱死与牵引控制系数只按本阶段载具标定。
- 单一活动世界沿用 512 m 局部范围。零分配统计覆盖稳定行驶与预分配输入命令，生成、销毁、配置插件、静态烘焙和场景装载在步间进行。未测试跨编译器位级一致性、Linux 或 TSan。

## Stage 2（规划）　多载具域与环境介质扩展

- **涉水与浮力**　按轮毂与车身采样水深、密度与水流速度，计算涉水阻力、发动机进水熄火阈值及水面载具浮力/舵效；任一水体采样返回 `Pending` 同样触发整步冻结。
- **多域统一接口**　与 `engine/transport`（`bus`、`metro`、`railway`、`maritime`、`aviation`）对齐，按需扩展多轴重卡/公交、轨道牵引载具、水面船只与基础飞行器，共用同一套输入锁存、快照插值与 `LocalGrid` 输出协议。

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
| Stage 2 介质 | 涉水与浮力采样遇 `Pending` 严格冻结；干/湿/雪/冰四种路面制动距离与侧滑阈值符合单调物理预期 |
| Stage 3 耦合 | 1,000 次受阻环境上下车穿墙 0；行驶与转弯载具内 `LocalGrid` 进出 1,000 次脚锚误差 < 1 mm；Luau 钩子拦截与改装命令 100% 生效且无野句柄崩溃 |
| Stage 4 呈现 | 60 Hz 模拟配 120/240 Hz 渲染零额外输入延迟；1,000 次高速遮挡切换追尾镜头穿墙 0；3D 车机屏幕离线/离开视野自动降帧不拖垮主帧率 |
