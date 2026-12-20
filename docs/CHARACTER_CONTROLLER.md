# OMG 角色控制器

**交付边界**　Stage 1 提供 [omg_physics 的运动学胶囊](../engine/physics/character_controller.hpp)、[无头测试](../tests/character_kernel.cpp) 和 [微基准](../tools/character_bench.cpp)。Stage 2 已提供[动作与水体接口](../engine/physics/character_locomotion.hpp)。Stage 3 已提供[角色耦合入口](../engine/physics/character_coupling.hpp)。Stage 4 已接通[快照](../engine/physics/character_snapshot.hpp)、[镜头](../game/character/camera.hpp)、[双脚 IK](../game/character/animation.hpp) 与 [glTF 蒙皮](../game/character/model.cpp)。四阶段已接入[可玩星球会话](#可玩星球会话)，在 Windows DX12 上验证了运行时与实际渲染。

## 单一写入者与数据流

沿用 [PHYSICS §1](PHYSICS.md)。每个角色只能有一个位置写入者。会话选用新控制器时，停用该角色旧移动路径，禁止把角色再注册成受重力积分的动态刚体。动画根运动只能提出位移意图。世界、渲染和存档只读已提交状态。

```text
设备事件 → 按 tick 锁存纯值 LocomotionInput 或 CharacterInput → 固定步模拟
  ├─ 3  取同一 tick 的 LocalGrid，门扇先扫静止角色，再确定角色可行空间
  ├─ 2  水体与动作决策 → 1  胶囊恢复、姿态、扫掠、支撑 → 提交或整步撤销
  ├─ 3  成功后发布下一步的刚体推力请求，失败丢弃
  └─ 1  previous / current → 4  只读快照页 → alpha 插值、动画、Foot IK → Model → Planet 常驻网格及骨骼矩阵
设备最新视角增量 ────────────────────────────→ 4  本渲染帧直接旋转镜头
```

数字表示阶段。接入时用 [FrameClock](../engine/core/frame_clock.hpp) 的固定步数与插值系数，步长匹配构造配置。暂停不推进，冻结不积攒欠步。Stage 1 的两帧值由模拟线程持有，`sample` 与 `step` 不可并发。跨线程展示需在步后发布不可变快照页，等最后一个读者释放后再复用。

## Stage 1　已实现的固定步内核

- **输入与单位**　默认 60 Hz。构造时指定脚底 `dvec3`、单位正交的 `up/forward`、姿态和配置。站立 1.80 m，蹲伏 1.15 m，共用半径 0.26 m。测试静态断言站姿与 `city::home::bodyHeight/bodyRadius` 一致。每步输入为世界期望速度（m/s，投影至地平面）、目标姿态、接地起跳速度及绕局部竖轴的偏航增量（rad）。非法配置、姿态、输入和插值参数抛出 `invalid_argument`，无有效重力方向抛出 `domain_error`。
- **局部坐标**　按步初 `Gravity::at` 的负单位方向更新上轴，最短旋转搬运朝向后施加偏航。用脚底作 [LocalFrame](../engine/physics/rigid_world.hpp) 原点，局部 Z 对齐重力反向。世界三角形先用双精度减原点，再用 float32 做窄相。提交只加 `frame.offset(局部位移)`。着地时竖直速度清零，曲率造成的旧切向速度投影不能触发离地。
- **查询与事务**　同一步借用同一 [StaticView](../engine/physics/static_stream.hpp)。步初恢复、每一段扫掠都以两端轴段的世界 AABB 加半径、1 mm 皮肤及数值容差检查 `coverage`，再由 `visit` 访问真实区块 BVH。踏面短射线也预查覆盖。任一必要查询缺块即返回 `waitingForCoverage`。状态和输入产生的偏航、蹲起全部撤销，`previous = current`。补块后只执行当前步。
- **分离与扫掠**　`collideFacet` 逐轮取最深接触的最小法向修正，最多推出 6 次，默认累计预算 0.12 m，复查仍重叠或超预算返回 `trapped`。扩展 [continuous](../engine/physics/continuous.cpp) 的 `sweepLinear`，固定朝向沿当前分离轴用间距除以闭合速度推进，包住面、边和顶点。2 µm 接触带内终止，32 轮耗尽返回 `sweepExhausted`。失败同样折叠快照。沿用刚体胶囊几何与接触算法，试步只用栈上值。
- **约束与支撑**　最多 6 轮扫掠。单面移除入射分量，两面沿单位化的叉积投影，封闭第三面终止余量。沿 `-up` 探测，法线点积达到 45° 对应余弦（含浮点容差）为 `grounded`，陡面为 `tooSteep`，无支撑为 `airborne`。缓坡按切平面行走，陡坡移除上坡输入并把重力投影到坡面。离地用半隐式重力步进。
- **台阶与净空**　接地遇阻先保留直滑结果。向上扫至可用净空，最多 0.28 m，水平前扫，再下扫找可站立落点。只有实际踏面未超高、落点抬高且沿输入方向比直滑更远才采用。圆弧接触陡峭时，用 `rigid::cast(view, ray)` 在棱内侧核实踏面。未起跳的接地运动结束后向下最多吸附 0.28 m。蹲转站将短胶囊上扫高度差，命中返回 `blockedByCeiling`，仍允许蹲行。
- **输出**　`advanced` 表示本步已提交，受阻时位移可为零。`velocity()` 是去除推出修正的运动速度，着地不携带爬阶竖速。`sample(alpha)` 使用 double 位置差和姿态四元数球面插值，姿态枚举离散切换，冻结时精确复用当前位姿。

## Stage 2　已实现的动作与水体

[CharacterLocomotion](../engine/physics/character_locomotion.hpp) 内含唯一的 CharacterController。每个固定步调用一次 `step(view, gravity, environment, input)`，从 `controller()` 只读位姿和速度。原 Stage 1 调用方仍可直接使用速度接口。**同一角色不可分别推进两个入口**。动作层与内核共用 [Motor](../engine/physics/character_motor.hpp) 的局部坐标、胶囊扫掠、接地、恢复与净空检查。

`LocomotionInput` 输入为世界方向（长度 0–1）、速度档、跳跃和攀爬按下事件、竖直游动量（−1 至 1）、偏航。按键边沿由调用者锁存至成功消费。返回的 `from/to` 表示唯一一次状态提交，`Action` 区分无动作、起跳、缓存、拒绝、开始、推进、完成或中止。攀爬失败附带 `ClimbRejection`，姿态变化单独返回。未知覆盖时 `from == to`，计时器、动作段、速度、支撑和 tick 不变，双快照折叠。

### 地面、腾空和输入窗口

| 状态 | 进入、控制与退出规则 |
|---|---|
| Grounded | 可站立且无足够水深。Walk / Jog / Sprint / Crouch 默认 1.6 / 3.5 / 6 / 1.2 m/s。每步向目标速度收敛，加速与制动分别为 22 / 30 m/s² 乘采样摩擦系数，默认系数 1。受梁阻挡保持蹲速。 |
| Sliding | 超过 45° 即限制上坡驱动，保留下坡惯性并叠加坡面重力。退至 44.5° 才重新站稳，失去支撑转腾空。滑坡不授予跳跃资格。 |
| Airborne | 失去支撑或主动起跳。无输入保持水平动量，水平控制增量上限为 4 m/s² 乘步长和输入幅度，落地按新支撑和水深分类。 |
| Mantle / Vault | 合法请求锁定几何路径。动作中重复请求会被拒绝，已有路径继续前进。正常结束重新探地，遇阻时中止并重判当前支撑。 |
| Wading | 水深达到 0.08 m 且有可站立地面，退至 0.03 m 以下退出。按浸没比例和阻力系数把目标速度向当地水流速度移动。 |
| Swimming | 吃水达到 1.15 m，脱离地面。已有游泳状态在浅于 0.95 m 时向下探岸，命中合法缓坡才涉水。没有支撑时允许上浮越过平衡线，脚部离水后再转陆地或空中。 |
| Underwater | 头部没入水面或主动下潜。支持水平划水和竖向推力，停止下潜且头部露出 8 cm 后恢复水面游，持续按上浮不再产生出水推力。 |

**跳跃**　默认初速 5 m/s。仅 Grounded 自然失去支撑后接下来的 6 个成功 tick 保留离地宽限（Coyote Time）。空中预按跳跃（Jump Buffer）在当前步或随后 6 步内命中 Grounded 时生效。触地即改为 Airborne 并设置向上速度，下一步开始离地，不对同一步剩余时间再积分。缓冲起跳优先于同帧失败的攀爬请求。两窗口均可设为 0，滑坡、入水、起跳和动作接管会清除资格。

### 实体翻越

[探测与推进](../engine/physics/character_climb.cpp) 只依赖当前 StaticView。主动请求时先按水平意图扫躯干，静止时按朝向探测。要求正对墙面（迎面点积 ≥ 0.7，法线上轴分量绝对值 ≤ 0.25）。从最大高度向下探顶，沿行进方向每 5 cm 追踪顶面，首次落差处二分 12 次。厚度仅测到判定翻越或容纳站姿所需的范围。

- 默认低障碍高 0.40–1.25 m，厚度 ≤ 0.75 m 且远侧可落脚时优先 Vault。否则尝试可容纳胶囊的顶面，最高 2.10 m。水面游直接选 Mantle。高度相对当前脚底，含水中吃水深度。
- 从当前安全姿态预扫上抬、四段拱形前移和落脚。站姿受顶阻挡时复核蹲姿，均不通行则明确拒绝。缓存世界双精度路径、墙体区块键、特征、几何修订和场景代次。每 tick 复查覆盖、区块变化和当前段，默认最大速度 4 m/s。原几何复挂可继续，墙体修订失效或出现新阻挡则停在最后安全位姿，不可表示的增量返回 `noProgress`。
- 该协议在三角网格上作有限采样。5 cm 以内的地形断续可能改变动作选择，最终通行仍以完整胶囊扫掠为准。没有触发盒、骨骼根运动或终点瞬移。

### 水体与事务

`WaterResult = std::variant<Dry, Submerged, Pending>`。环境按世界脚底、局部上轴和 tick 返回水体 ID、世界水面点及单位法线、沿上轴的脚底水深、浸没比例、流速与密度。默认环境为干地。接入海洋、湖泊或河道时应提供该地对应的采样器，缺数据返回 Pending。回调在步外绑定，同步只读，使用同代环境，供方也须避免步内分配。

沿上轴的净加速度为 `|g| × (水密度 × 浸没比例 / 角色密度 − 1)`。相对水流速度用隐式线性阻力积分，另加划水推力，再用同一胶囊滑移求解水底与墙面。默认角色有效密度 750 kg/m³。在淡水 1,000 kg/m³ 且浸没比例按 1.80 m 线性计算时，平衡吃水为 1.35 m。步初、拟提交位置及吸附修正后的位置都采样，任一 Pending 撤销整步。非法回调数据抛出异常，不能当作干地或普通受阻。

## Stage 3　已实现的刚体、门扇和移动空间耦合

[CharacterCoupling](../engine/physics/character_coupling.hpp) 包装同一个 CharacterLocomotion。调用方给出非零角色 ID、初始姿态和配置。默认有效质量 80 kg、最大推力 1,200 N。角色不占刚体槽位。由所属会话在模拟线程按下列顺序推进，角色与 World 使用相同固定步长。

1. World 所有者先消费上一个成功角色步产生的请求。对每项调用 [World::impulseAt](../engine/physics/rigid_world.cpp)，按结果处理 `applied / staleHandle / immovable`。一个请求只消费一次，切换空间前交付给原 World。
2. 推进一次 World，完成后锁定该步的静态视图和刚体读端。调用一次 `CharacterCoupling::step(view, world, gravity, env, input, door)`。未提供门时省略最后一项。保持静止的门也须传入，目标角等于当前角。
3. 读取 `movement`、`obstruction`、`door`、`support` 和 `pushes`。请求 span 借用控制器的固定数组，到下次步进或换空间前有效。若需异步消费，须在此之前复制到所有者的预分配队列。
4. 只有整步成功才提交门角、角色位姿、状态、动作计时器和支撑锚点。遇到缺块、夹死或扫掠预算耗尽，角色回到试算前，上一帧折叠至当前帧，门角不变，返回空请求。事务范围不含 World 已提交的上一段运动。

### 刚体接触与推力

[提交态查询](../engine/physics/rigid_internal.hpp) 单独预分配 DynamicTree，以防求解器的预测代理或回滚过程泄露给角色。创建、销毁、换形和提交时维护包围前后质心和旋转的代理。按 AABB 查询稳定 ID 顺序的复合体子形状，借用的 PartView 仅在回调中有效，查询期间不可修改世界或嵌套使用同一查询缓冲。该索引随容量线性增加常驻内存和移动体提交成本。

[角色窄相](../engine/physics/character_obstacles.cpp) 使用相同局部帧与胶囊，处理 Ball、Box、Capsule、ConvexHull 和复合体。角色属于默认组 1，仅与匹配掩码的 core 实体阻挡，跳过 trigger 和单向 debris。先按刚体已提交的前后位姿与乘客运输路径做相对扫掠，再按终态检查角色输入。覆盖恢复、滑移、站起、支撑和翻越路径。动态对象与门能挡住翻越。星球接入后，攀爬目标可锁定静态三角面或稳定的刚体几何。

- 位移受限时按实际接触法线滑行并报告 `blocked`。轻箱也要等刚体真实移动后才能继续前进。直滑被上阶方案替代时撤销直滑的候选请求。
- 法线 n 从角色指向物体。接触点速度为 `v + ω × (p − center)`。用法向相对闭合速度的正部除以 `1 / m角色 + 1 / m目标` 得到冲量幅值，再按该步剩余推力预算截断。站立时使用一个步长的重力速度增量产生偏心载荷。默认每步总预算为 20 N·s。
- 请求数组有 16 槽。当前写入点上界为来袭接触 1 次、滑移 6 次和最终支撑 1 次，台阶只探测，成功时撤销滑移请求。写前检查实际容量，超限返回 `pushCapacity` 并撤销整步。同句柄且接触点在一层皮肤内的重复投影只计一次。冲量、法线和双精度接触点都在所属 World 的坐标中。
- 所有者校验句柄代次、运动类型和数值，动态体在收到请求时唤醒整座睡眠岛。线速度增加 `J / m`，角速度增加 `R I⁻¹ Rᵀ ((p − center) × J)`。过期句柄不会命中新槽，固定体和运动学体不接受冲量。

### 门扇先扫后走

[DoorLeaf](../engine/physics/character_door.cpp) 的铰链局部 Z 是转轴，门板和把手分别给出关闭姿态下相对铰链的盒中心和半尺寸，目标是绝对弧度。先对每个盒的旋转包络检查覆盖。转轴平行胶囊时，在门坐标系解析求圆轨迹与膨胀盒四边、四角弧的最早进入角，垂直距离决定截面半径。倾斜轴使用带偏心旋转的连续扫掠。已处在皮肤内且继续逼近时限制在起角，反向离开仍可行。取两个盒的最早接触角，返回 `doorBlocked`，再用安全门位试算角色。旋转包络按完整圆柱保守取界，边界附近可能提前等待邻块。

### 载具与室外平台

- **载具**　在步间以同一不可变 [LocalGrid](../engine/physics/physics_space.cpp) 样本执行一次 `enter` 或 `leave`。两帧脚底、上轴、朝向和当前速度一起转系，入舱扣除载具线速度和 `ω × r`，出舱加回。换空间清除旧支撑锚点，旧场景的翻越动作在读取旧目标覆盖前中止。渲染端必须将 `sample(alpha)` 从当前所属空间变回世界。
- **舱内**　传入舱内静态表、刚体世界、门和局部输入，使用 `Gravity(grid, worldAcceleration)`。物理重力定向，地面约束承担静止反力，空中与游动使用含平移、离心、科里奥利和角加速度项的有效加速度。每 tick 只在所属空间推进一次。
- **室外平台**　保存支撑句柄和刚体局部脚底锚点。下步按新位姿恢复位置及朝向，扣除旧接触点速度后进行相对行走，最后继承新接触点速度，起跳时保留平台动量。同速栏杆仅按相对扫掠处理一次。运输被其他实体夹死则整步撤销。
- **时间分辨率**　读端仅保存一对已提交位姿，按质心直线和最短旋转弧重建运动。调用方须逐个物理步消费，不保证重建跳过的中间轨迹或单步超过半周的旋转。一次联合调用处理一扇门与一个角色，尚无多人同时争用一扇门的仲裁。

## Stage 4　已实现的展示层

### 线程与时间边界

1. 会话按序号锁存 `YawSample`，偏航弧度累计且不取模。固定步传入最新累计值减去上次成功消费值，仅在 `advanced` 后确认消费。回滚保留原消费序号和角度，`CoupledResult.appliedYaw` 为零。
2. 模拟线程在改变刚体成员或换空间前调用 `capture(actor, result, world, consumed, grid)`。快照保存两帧位姿、速度、姿态、支撑、动作、落地事件、tick、步长和偏航。可选 `GridFrames` 保存前后舱体变换，过门槛时用同一变换转换两端。冻结时折叠姿态、舱体和甲板变换。已销毁支撑即使复用槽位也不会随冻结帧发布。
3. `CharacterExchange` 与刚体共用[三页租约](../engine/physics/snapshot_exchange.hpp)。单写者保留非最新且无人借阅的页，在锁外拷贝，提交时复核停机状态。若 `publish` 返回 `busy`，调用方保留待发值重试。读者以 `acquire()` 取得最新页，帧末释放 `Lease`。引用不得超出租约寿命。需完整事件序列的消费者须逐 tick 读取，最新页不会保存被跳过的事件。
4. 展示线程另取同一模拟空间的只读 `StaticView`，按帧归还以免长期阻塞静态挂载。刚体只在创建或换形时构造不可变形状集合。甲板快照共享该集合并复制两帧刚体值，销毁后旧页仍能探测旧几何。展示层不查询可变 World。停机先 `stop()` 关闭新借阅与发布，再 `drain()` 等待在途写入和所有租约，汇合线程后销毁交换器和静态表。

### 高刷镜头

- [球扫](../engine/physics/static_stream.cpp) 与射线共用有序格网和行星锥体遍历。半径扩展覆盖区间和四路 BVH 子节点边界，面内解析求交，边角复用 Ball 连续碰撞并以双精度闭区间处理擦边。距离为球心行程，命中点在面上，初始重叠返回零距离。未知区间早于最近命中时返回 `Pending`，格角和行星锥边可能保守地提前收臂。
- [CharacterCamera](../game/character/camera.cpp) 先将前一姿态绕当时的上轴旋转 `appliedYaw`，使两端处于同一输入序号，再按 α 插值。甲板转动与重力对齐仍能平滑呈现。随后叠加 `latest.radians − consumed.radians`，本帧绝对俯仰限于 ±85°。位置使用双精度差值，完成碰撞后只转换一次到舱外世界坐标。
- 眼高在 0.98 和 1.62 m 间指数过渡，从蹲姿眼高沿上轴扫球检查低梁。第三人称从锚点沿视线反向扫球，默认半径 90 mm、余量 5 mm、臂长 3.2 m。第一人称目标臂长为零。切换和伸长按 `1 − exp(−12 dt)` 阻尼，遮挡立即截短，未知覆盖时收回锚点。近裁面应包含在所配半径内。当前相机只查静态流送几何，未加入动态门扇和刚体遮挡。

### 动画与双足

- 每名角色各有一个 [CharacterAnimationDriver](../game/character/animation.cpp)。外观变化时用 `Model::legs(profile)` 取得形变后髋、膝、踝绑定点。扣除支撑点速度与自转后推导切向速度、归一化转速、步相和步态权重，混合蹲伏、游动、攀爬、滑坡与腾空信号。起跳、落地和攀爬完成按读到的 tick 去重。
- 从预测足底上方 0.55 m 沿负上轴投射 1.1 m，同时探测静态表与当前刚体支撑的插值几何。记录支撑 ID、句柄代次、局部锚点、法线、距离与状态。支撑期逐帧复验锚点，摆动期抬脚降权，缺块或离地后每秒最多减去 12 的权重。短暂断流后重获支撑，旧目标到新目标的追赶速度限于 3 m/s。
- 根据两腿可达距离下移骨盆，余弦定理解算膝弯曲，脚掌对齐法线。输出 glTF 绑定空间的髋、膝、踝局部旋转。`Pose` 前三项仍为 `gait_phase, gait_weight, seated`。默认无 `motion` 时沿用原关节及贴底逻辑。启用时保留足底相对高度。CPU 读回仍可调用 `Model::evaluate`，Planet 使用 `Model::joints` 驱动顶点蒙皮。IK、动画和镜头均无物理位姿写接口。

## 四阶段验收门槛

| 阶段 | 量化门槛 | 证据范围 |
|---|---|---|
| 1 运动学 | 各角与跨缝 1,000 步，横偏和远近轨迹差各 < 0.1 mm。20 级双向连续接地。冻结 600 步零漂移。三轮单步 p95 各 ≤ 150 µs，步内分配 0 | 下表为本机实测 |
| 2 动作 | 8 状态各 100 次进出，无非法转移。实体几何正反例各 100 次，越障穿透 0。海、河、湖各冻结 600 步，位移 0。混合单步 p95 ≤ 150 µs，步内分配 0 | 下表为本机实测 |
| 3 耦合 | 1,000 次推物零超限，当步唤醒。1,000 次门扇零夹穿。1,000 次过舱位置及速度误差 < 1 mm 和 1 mm/s，600 步锚点误差 < 1 mm。三轮角色 p95 ≤ 180 µs，步内分配 0 | 见 Stage 3 验收记录 |
| 4 呈现 | 60 Hz 模拟配 120/240 Hz 渲染，旋转额外等待 0 个模拟步。1,000 次遮挡与缺块切换，镜头穿墙 0。支撑期脚锁相对漂移 p95 < 1 cm，10,000 次发布无撕裂。展示更新 p95 ≤ 50 µs，热路径分配 0 | 见 Stage 4 验收记录，含无头蒙皮重放 |

### Stage 1 验收记录

代码候选 `00a1c15`，基线 `e5005a8`。Windows x64，Intel Core i7-6800K，MSVC 19.52，Ninja，CMake Release，物理库 `/O2 /Ob3 /fp:precise`。数值来自测试断言或 XML 属性。位置与几何接触相差约一层皮肤。

| 夹具 | 结果 |
|---|---|
| 30°、60°、90° V 形墙角各 1,000 步，空中沿折痕下落后持续斜推 | 未穿墙，停靠后漂移 < 0.1 mm，反向一步移出 > 49 mm。另测 180 m/s 撞薄墙保留切向位移 |
| 4 块、8,192 个共面三角形，过 3 条块缝，1,000 步行走 30 m | 逐步保持接地，最大横偏 0 µm |
| 20 级 0.28 × 0.18 m，双向各 340 步 | 每步前进并接地，单步高度变化 ≤ 182 mm，脚底相对解析圆弧下界的间隙 ≤ 8 mm。0.40 m 墙和低梁拦阻成功。仅余 1.82 m 净高的合法台阶通过，配置 4 cm 时拒绝 6 cm 台阶 |
| 60 / 600 Hz 斜推各 1 s | 44°、45° 稳定上行。46°、60° 持续过陡并下滑，未借微步上攀 |
| 1.40 m 通道，1.15 m 蹲行 | 顶部阻挡时拒绝站起，离开净空限制后恢复 1.80 m。另测 1 cm 重叠恢复与双面夹死回滚 |
| R = 6,371,000 m，纬度 0°、45°、89.99°，每处 1,000 步 | 球面三角带平移 (10⁷, −10⁷, 10⁷) m 后最大轨迹差 0.0308 µm，上轴与局部法线的向量差 < 2×10⁻⁷，行走后可起跳 |
| 6 m/s 接近空槽，冻结 600 步 | 位置、速度、支撑与朝向不变，α 为 0、0.25、0.5、1 时样本严格相等。挂载后一步前进 0.10 m，无追补下落。另测站起、抬升、下探单独缺块 |

**基准方法**　每轮重建 10⁷ m 锚点的三层 BVH，共 1,884 个三角形。单角色在中层往返两段十级楼梯、平台、坡道和两端墙角，每次抵达后持续斜推 12 步。每轮预热 600 步，采样 3,000 步，p95 取第 2,850 个有序样本。只计时 `step`，建场和写盘在外。每轮重新验证探针能捕获真实分配，计数包括预热期。

| 轮次 | 单程穿越 | p50 µs | p95 µs | 最大 µs | Release PMR / 全局 new | 调试 CRT 复测 PMR / new / CRT |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 12 | 18.7 | 51.4 | 113.7 | 0 / 0 | 0 / 0 / 0 |
| 2 | 12 | 17.9 | 49.6 | 81.6 | 0 / 0 | 0 / 0 / 0 |
| 3 | 12 | 18.0 | 50.3 | 133.8 | 0 / 0 | 0 / 0 / 0 |

调试堆钩子仅在 `/MDd` 可用，单独用优化构建复测分配，不混入 Release 时延。原始数据在本地 `build/char-samples.csv`、`char-summary.csv`、`char-crt.csv` 和 `char-crt-summary.csv`。

### Stage 2 验收记录

从 `7034a1c` 开始，先用独立提交 `9b28f15` 修正空中接触，再在 `4c8b070` 对同一候选编译和验收。Windows x64、Intel Core i7-6800K、MSVC 19.52 Hostx86 → x64、Ninja Release。独立 QA 逐名比对基线的 122 项，无缺失或重复。增加两项内核与 17 项动作测试。

| 验证 | 实测 |
|---|---|
| [空中接触](../tests/character_kernel.cpp) | 90 步跳上 0.50 m 薄墙顶棱，胶囊与速度有限，逐步通过几何距离断言。下落擦过倾斜悬挑，修复前竖速从 −2.289 m/s 归零，修复后 8 步连续向下加速 |
| [陆地动作](../tests/character_locomotion.cpp) | 100 轮滑坡、接地、跳跃、落地，拒绝陡坡跳跃和无效翻越。坡角在 45° ± 0.08° 交替 100 步，保持 Sliding。窗口配置为 4 tick 时，第 4 步有效、第 5 步过期。覆盖摩擦系数 0.2 / 1、四档速度与空中反向输入 |
| [几何正例](../tests/character_climb.cpp) | 薄墙 Vault、高台 Mantle、水中攀码头、厚低台改选 Mantle 各 100 次，400/400 完成。交替上轴、朝向和 10⁷ m 平移，逐步通过胶囊轴段到障碍截面的距离断言，未穿透。动作中重复请求被拒绝 |
| 几何反例与热更新 | 超高、低梁、厚且封顶、陡顶、无远岸、斜入和无墙各 100 次，700/700 明确拒绝。途中卸载复挂、换墙、独立槽新增梁各 100 次，分别冻结恢复或留在最后安全位姿中止。另测过小进度无法写入 double 时中止 |
| [水域](../tests/character_water.cpp) | R = 6,371,000 m 球面海洋、+2,400 m 湖泊和坡度 2.5% 的流动河道。各平衡 420 步，吃水 1.35 ± 0.04 m。各冻结 600 步另加 1 次终点缺样，位姿、速度、tick 与插值严格静止，恢复后与未冻结对照一致 |
| 水态转换 | 涉水、水面游、潜水各 100 轮进出，拒绝地面跳跃。入水及游泳临界值各 ±8 mm 扰动 120 步无反复。另测水底与墙面、持续上浮、顺流漂移、缓岸 Swimming → Wading → Grounded、退水起跳、非法采样 |
| 回归 | Release CTest 141/141，随机顺序逐项重复两次 282/282，动作套件种子 8271–8275 共 85/85，MSVC ASan 141/141，均无跳过。独立代码复审通过 |

**混合基准**　`--locomotion` 使用 10⁷ m 锚点、三层共 696 个三角形。单角色从 60° 陡坡出发，经过六级楼梯、坡道、0.70 m 低墙、1.50 m 高台、落地和带流泳池，潜水、上浮后沿缓岸走出。每次抵达终点后在计时外重新起步。每轮重建场景，预热 600 步再计时 3,000 步。每轮均抵达对岸 5 次，采样中八态按枚举顺序分别占 700、240、128、185、220、307、916、304 步。计时仅含固定步，分配计数覆盖预热及重新起步。

| 轮次 | p50 µs | p95 µs | 最大 µs | Release PMR / new | 优化版调试 CRT 复测 PMR / new / CRT |
|---|---:|---:|---:|---:|---:|
| 1 | 4.5 | 26.7 | 119.0 | 0 / 0 | 0 / 0 / 0 |
| 2 | 3.1 | 22.9 | 81.7 | 0 / 0 | 0 / 0 / 0 |
| 3 | 3.1 | 23.0 | 78.8 | 0 / 0 | 0 / 0 / 0 |

原 1,884 三角形内核路线同步复测，三轮 p95 为 55.9 / 55.9 / 64.9 µs，高于上一次基线 51.4 / 49.6 / 50.3 µs。为消除水下竖墙内缝对滑移的干扰，候选三角形沿完整位移扫掠，同刻优先面接触。两次测量还受本机负载影响，未单独隔离各项成本。两条路线均满足 150 µs 的 p95 预算。

本地证据位于 `build/`，包括 `loco-qa.xml`、`loco-qa-shuffle.log`、`loco-random.log`、`loco-asan.xml`、`loco-summary.csv`、`loco-samples.csv`、`loco-crt-summary.csv` 与 `loco-kernel-summary.csv`。水域数据来自可重现的解析采样器和真实静态三角网格，该阶段的隔离测试不依赖星球水文生产者。平台和插桩限制同下文。

### Stage 3 验收记录

基线 `469e447`，代码候选 `290ba43`。Windows x64、Intel Core i7-6800K、MSVC 19.52 Hostx86 → x64、CMake/CTest 4.3.1、Ninja Release。独立验收与代码复审针对同一候选。以下为无头测试的观测值，非交互游戏测量。

| 夹具 | 实测 |
|---|---|
| [推力与唤醒](../tests/character_coupling.cpp) | 轻箱、重箱、靠墙箱、复合箱、双箱休眠岛各 200 次，合计 1,000 次。配置 120 N、60 Hz，单次上限 2 N·s，超限 0。靠墙箱无角色穿透。200 组睡眠岛均在接收冲量时唤醒两体。另测四类几何、过滤、过期槽位、偏心惯量、脚下木板倾转和高台推箱角速度方向 |
| [门扇与联合回滚](../tests/character_coupling.cpp) | 10⁷ m 锚点下 1,000 组门板、把手双向扫掠，无夹穿。相对解析解的最大限角误差 0.109090 µrad。与 `doorClear` 在门板及把手边界 ±4 mm 的四例一致。仅门扇缺块、终点水样缺失、夹死均回滚。另测起点已在皮肤内时的关门与反向开启 |
| [移动空间](../tests/character_platform.cpp) | 10⁷ m 锚点、速度分量 130 和 12 m/s、角速度 0.7 rad/s，1,000 次往返。位置最大误差 0.001863 µm，速度最大误差 0.121574 mm/s。α 为 0、0.25、0.5、1 时方向向量最大差约 10⁻⁶，切换未推进 tick |
| 支撑与相对运动 | 旋转加速舱内静止 600 步，脚底漂移 0 µm。甲板平移、升降并旋转 600 步，最大锚点偏差 0.023017 mm。舱内行走、蹲起、跳跃、推物、限墙及动态箱顶行走起跳通过。6 / 48 m/s 同速栏杆未重复推移，240 m/s 来袭面板未漏判，两侧同时夹击时回滚 |
| 回归 | 原 141 项逐名保留，新增 23 项 CharacterCoupling。Release 164/164，全组随机顺序逐项重复两次 328/328，耦合专项种子 9531–9535 共 115/115，MSVC ASan 164/164 |

**耦合基准**　`--coupling` 每轮重建 242 三角形的舱内静态 BVH、32 根固定柱、160 kg 动态箱和带独立把手的门扇。在 10⁷ m 附近以 2.2 m/s² 加速升降并绕轴旋转。每轮预热 600 步、采样 3,000 步，p95 取第 2,850 个有序样本。每轮采样期完成 20 次往返，应用 385 次上一 tick 的请求，门扇受阻 20 次。

| 轮次 | 角色 p50 µs | 角色 p95 µs | 角色最大 µs | 含刚体的整步 p95 µs | Release PMR / new | 调试 CRT 复测 PMR / new / CRT |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 38.5 | 99.5 | 284.6 | 199.7 | 0 / 0 | 0 / 0 / 0 |
| 2 | 37.1 | 79.4 | 241.7 | 115.8 | 0 / 0 | 0 / 0 / 0 |
| 3 | 35.0 | 72.3 | 115.7 | 108.1 | 0 / 0 | 0 / 0 / 0 |

180 µs 门槛按 `CharacterCoupling::step` 墙钟时间验收，包含门扇限角、平台运输、角色运动和请求生成。三轮 p95 均达标。额外的整步计时含载具样本、请求应用和整个刚体世界求解，首轮 p95 为 199.7 µs。单步峰值仍可能超过预算。分配计数涵盖预热与采样，调试 CRT 用优化的 `/MDd` 单独复测。

本地证据在 `build/`，包括 `c3-final-qa.xml`、`c3-final-shuffle.xml`、`c3-final-random.log`、`c3-final-asan.xml`、`c3-final-summary.csv`、`c3-final-samples.csv` 和 `c3-final-crt-summary.csv`。平台和插桩限制见下文。

### Stage 4 验收记录

基线 `7f205ae`，容量修复 `dbb7097`，最终代码候选 `e0655d4`。Windows x64、MSVC 19.52 Hostx86 → x64、Ninja Release。独立 QA 与复审使用同一提交。

| 夹具 | 观测值 |
|---|---|
| [推力容量](../tests/character_coupling.cpp) | 单步撞入 12 个轻箱的共面堆叠，角色被阻挡且不穿箱。共面运动在首个平面停止。另将这 12 个目标逐个送入同一累计器，校验各项及约化质量冲量总和、满槽重复点归并和新增点显式报错。ASan 未报越界 |
| [球扫](../tests/character_sweep.cpp) | 10⁷ m 附近 1,000 次球面对照，最大误差以 µm 保留六位小数为 0.000000。覆盖零程、相切、边角、缺块前后顺序和行星跨面 |
| [相机](../tests/character_camera.cpp) | 1,000 次室内急转和遮挡、缺块切换，穿墙穿地 0，球心最小净距 91.087417 mm。60 Hz 模拟，120 / 240 Hz 各 10 秒，每帧输入额外等待 0 步。最大偏航误差分别为 0.391726 / 0.501701 µrad。半径 6,371 km 的极区弧线，最大眼位误差 0.005268 µm。另测跨舱、旋转甲板上的偏航插值、甲板销毁复用后冻结 |
| [足底](../tests/character_animation.cpp) | 四路各行走 285 步，每步 4 帧。由关节局部旋转正向重建鞋底，相对于本次触地位置在支撑坐标系测量。平地、20 级台阶、斜坡、旋转甲板 p95 分别为 0.045836 / 4.598333 / 3.594280 / 0.045836 mm。缺块与恢复、离地、游泳、攀爬淡出、形变骨长和有限网格通过 |
| [交换与重放](../tests/character_presentation.cpp) | 两读者、10,000 次发布，撕裂 0。持租约停机排空、背压、换形与销毁后旧页读取通过。两套独立会话各推进 10 个 60 Hz 固定步，120 Hz 对照 20 帧，240 Hz 对照 40 帧。每帧比较刚体位置、角色采样、相机、动画、香洲角色网格全部顶点属性与索引，差异 0。使用仓库 human.glb，未验证跨编译器位级一致性 |
| 回归 | 原 164 项逐名保留，加 1 项容量、18 项展示、3 项既有 glTF / 香洲角色及档案测试。Release 186/186，随机顺序每项两次 372/372，展示种子 9721–9723 共 54/54，MSVC ASan 186/186。室内运动与球岛源文件无改动 |

**展示基准**　[omg_character_bench --presentation](../tools/character_bench.cpp) 每轮重建 242 个静态三角形的走廊。角色以 60 Hz 行走，240 Hz 更新视角并反复撞墙收臂、解除遮挡。每轮预热 600 帧，采样 3,000 帧，p95 取第 2,850 个有序样本。每帧要求两脚命中。墙钟计时从借阅到释放，含眼高与弹簧臂球扫、动画、双脚探针及两骨求解。分配计数还覆盖预热、角色步与发布。完整 CPU 网格生成和绘制不在该预算内，原有 `Model::evaluate` 与 `avatar` 会为输出分配内存。

| 轮次 | p50 µs | p95 µs | 最大 µs | Release PMR / new | 优化调试 CRT 复测 PMR / new / CRT |
|---|---:|---:|---:|---:|---:|
| 1 | 4.5 | 7.8 | 162.0 | 0 / 0 | 0 / 0 / 0 |
| 2 | 2.9 | 5.4 | 14.3 | 0 / 0 | 0 / 0 / 0 |
| 3 | 3.0 | 6.1 | 61.9 | 0 / 0 | 0 / 0 / 0 |

三轮 p95 均低于 50 µs，单帧峰值仍可能超过该值。测试机没有创建文件符号链接的权限（WinError 1314），`xiangzhou.profile` 用 NTFS 目录 Junction 验证拒绝非普通文件，文件符号链接分支未测。无头测试验证了网格数据和接口，未验证实际显示延迟、GPU 画面或玩家操控手感。其他平台限制见文末。

本地证据位于 `build/` 下的 `c4-final-qa.xml`、`c4-final-qa-presentation.xml`、`c4-final-qa-results.txt`、`c4-final-random.log`、`c4-final-shuffle.log`、`c4-final-asan.xml`、`c4-final-summary.csv`、`c4-final-samples.csv` 及对应的 `c4-final-crt-*.csv`。

## 可玩星球会话

[planet::Session](../game/runtime/planet_session.cpp) 在固定路线的交互会话中把地表控制交给 [PlanetSurface](../game/runtime/planet_surface.cpp)。执行 `build/dx12/omg_runtime.exe --planet --planet-play` 可直接落在草坡附近。单用 `--planet` 可从轨道用滚轮降低高度。高度降至 2 m 以内且脚下活动瓦片至少为 L18 时接管。原有 `--planet --play` 仍走街区入口，`GroundedDistrict`、飞行与地表控制互斥。已有脚本路线保持原有导航和地形生成规则。

| 地表输入 | 行为 |
| --- | --- |
| WASD、左 Shift | 按当前视角投影到局部切平面移动，按住 Shift 临时冲刺至 6.00 m/s，松开后恢复巡航目标 |
| 左 Ctrl、空格 | 蹲伏和净空校验后站起、起跳，游泳时分别下潜和上浮 |
| F | 朝向障碍主动请求翻越或攀爬，水中也可请求上岸 |
| 鼠标、方向键、V | 帧内转向、俯仰，切换第一或第三人称 |
| 地表滚轮 | 每格 ±0.25 m/s，保留小数输入，在 0.65–4.80 m/s 内连续调节，默认 1.35 m/s，按 W 起步使用直立走姿 |
| O | 地表起飞的唯一按键。收回镜臂后升至 65 m，飞行期间仍可用滚轮改变高度 |
| R | 在地表重新载入外部 GLB 动作，失败时输出错误并保留先前有效的库 |

### 所有权和流送

1. [PlanetCollision](../game/runtime/planet_collision.cpp) 在活动集代次变化时只读取 `TileStream::active()`，用 `ActiveTerrain::capture` 和 `cookTerrain` 烘焙 L17 及以上的缝合网格。上传候选只服务渲染。按 Patch（含缝合掩码）和 checksum 在当前及上一个活动集查找缓存。新块在同步点烘焙，缓存命中无需重建 BVH。通过 `PlanetCover` 和双命令页整组卸载、挂载并回收旧租约。超出预留目录时完整构造下一张表再替换。粗轨道瓦片的球弦不能支撑角色。
2. [PlanetPhysics](../game/runtime/planet_physics.cpp) 按 60 Hz 在同一只读覆盖和向心重力场中先提交上一步的偏心冲量，再推进本地 World，然后由 CharacterCoupling 唯一写入脚底和朝向。地表期间不执行旧 `navigate()`，场景实体、飞行参数和存档只接收已提交值。缺块时停止追步、折叠展示位姿，未消费的偏航及按键边沿保留至成功步。起飞或着陆时额外眼高也做球扫，按活动支撑和当地水面较高者交接。快速下降等待近场瓦片期间保留采样眼位。
3. [水体查询](../game/runtime/planet_water.cpp) 先查覆盖，再用[地表生成器](../engine/terrain/surface.cpp)的同一水文函数计算水面、法线、浸没、密度和流速。海面半径为星球半径，默认 6,371,000 m。湖面由 L16 盆地边缘的最低溢流高程估计，河道按侵蚀强度切入最多 3.5 m，沿谷底坡向流动。采用稳态水位和流速，未求解随时间变化的洪水或潮汐。地表渲染水面和水下碰撞床共用瓦片拓扑。眼位入水后近处改画活动床面，在透明发丝混合前计算水下衰减。
4. 适合放置的干地最多生成两个密度为 18 kg/m³ 的动态补给箱。碰撞体和[箱体网格](../game/runtime/planet_cargo.cpp)共用尺寸。超过 24 m 暂存状态，回到 18 m 内且覆盖就绪后恢复。新一次着陆重新布置。攀爬探针沿实际倾斜墙面寻顶，目标可为稳定支撑刚体。移动、换形或槽位复用导致目标失效时在最后有效位置中止。
5. 角色快照通过三页 `CharacterExchange` 发布。摄像机和动画驱动在渲染帧借阅同一页，按 `FrameTiming::alpha` 插值，`YawSample` 只叠加尚未消费的偏航。星球镜臂设为 4.15 m。第三人称使用存档档案或种子生成的档案，按实际腿长求双足 IK，通过 `Pose::motion` 更新每帧调色板，驱动常驻蒙皮网格。HUD 显示动作、视角和步速刻度。草木与散布装饰石没有独立碰撞体，地形岩坎和补给箱可交互。相机球扫覆盖静态地形。
6. `WorldSave` 保留已有格式。街区之外 `grounded=false`，保存球面方向、航向、观察高度、俯仰、视角模式、角色档案及环境。重新进入地表时在当前活动地面或平衡吃水线安放角色。瞬时跳跃、下潜深度、速度和箱体状态不跨会话保存。

### 首次接入的 DX12 复现与验收（CPU 蒙皮）

Windows x64、MSVC 19.52、Ninja Release，NVIDIA GeForce GTX 1050 Ti（4004 MiB，驱动 32.0.15.6094）。以下 PowerShell 命令使用已配置好依赖的 DX12 预设。截图在真实 Planet 会话中等待活动集就绪，重放固定步输入并提交末帧，`--terrain-only` 关闭聚落生成。默认星球种子、无存档。每次运行检查最终动作，收镜、推力和潜水另有结果断言。

```powershell
cmake --preset dx12
cmake --build --preset dx12
ctest --preset dx12 --no-tests=error
$dir = "build/planet-character-captures"
New-Item -ItemType Directory -Force -Path $dir | Out-Null
foreach ($case in 'hill','wade','swim','dive','jump','crouch','mantle','before','push','arm') {
    ./build/dx12/omg_runtime.exe --planet --planet-play --terrain-only --surface-replay $case `
        --headless --frames 1 --size 1120x720 --hour 15.2 --weather clear --validation `
        --capture "$dir/$case.png" *> "$dir/$case.log"
    if ($LASTEXITCODE) { throw $case }
}
```

截图和日志保留在本机 `build/planet-character-captures/`。下表是逐张打开原始 PNG 的观察，距离、状态和镜臂长来自对应日志。

| PNG | 固定步 | 画面与记录 |
| --- | ---: | --- |
| hill.png | 58 | 斜坡行走 3.137 m，双腿跨步，靴底靠近斜面，投影可见，未见明显悬空或陷地。左右脚 IK 权重 0.55 / 0.98。 |
| wade.png | 77 | 右侧为缓岸，水线切过大腿，迈步时腿部水下部分被水面遮挡。 |
| swim.png | 302 | 游出 9.735 m，头肩露出水面，手臂划水。修复了早期水面出现的破碎条纹。 |
| dive.png | 470 | 眼位在水下 0.549 m，可见有坡度的海床、蓝绿色水雾和屈膝泳姿，修复后头发轮廓完整。 |
| jump.png | 111 | 腾空约 1 m，抬膝张臂，脚和地面阴影分开。 |
| crouch.png | 90 | 骨盆下沉、双膝弯曲，两脚贴近草地，双足权重均为 1。 |
| mantle.png | 139 | 抬臂屈膝越过橙箱边缘，处于攀爬弧线上，落稳和从箱顶起跳由集成测试另验。 |
| before.png | 90 | 橙箱 A-07 在前，蓝箱 B-12 靠后，箱角和投影接地。初始沉降位移 0.0262 m。 |
| push.png | 164 | 蓝箱已在人物左后方，橙箱仍直立并贴地。32 次偏心冲量，橙箱距生成点 2.3992 m，包含初始沉降。未实现手掌抓握 IK。 |
| arm.png | 32 | 坡后遮挡使镜臂从 4.15 m 收至 3.5406 m。前景草遮住靴子，未见黑屏、穿坡或近裁面破口。 |

**本轮回归**　代码候选 `8c3017f`。独立 Release CTest 206/206，原 186 项按名核对零遗漏，另有 7 项 PlanetStreaming 和 13 项 PlanetCharacter。相同测试二进制两轮乱序各 206/206。PlanetCharacter 单进程乱序种子 22983 和 22984 各 13/13。实测包含活动集原子替换、跨面和极区、撤下覆盖后冻结 600 步再恢复、真实海岸往返、海面起降、海拔 3026.302 m 湖泊和 745.383 m 河道、推箱下坡、攀上箱顶并起跳、存档往返。径向水中攀爬与翻越的隔离测试使用受控的刚体、水面和地面，实景攀箱和海岸游泳各有独立回放。详细结果见 `build/pc-final-qa-results.txt` 和同名前缀的 XML 与日志。

**运行时**　DX12 预设 19/19（含 3 项 GPU 测试），17 个运行时 SPIR-V 模块通过 `spirv-val --target-env vulkan1.3`。10 个原有路线的短程运行均成功退出，`walk / cross / fast / churn / turn / down / up / settlements / unified-handoff / land-coast` 记录见 `build/pc-routes.txt` 及 `pc-route-*.log`。后两条分别确认轨道到街区再起飞、海岸 L19 落地。另以完整地表会话连续两次使用同一新存档，第一次保存修订 1，第二次恢复修订 1 并保存修订 2。两轮截图文件逐一比较 SHA-256，10 张完全相同，见 `build/pc-final-shots.csv`。调试层报告了清屏值与创建资源时的优化值不同的性能警告，未报告验证错误。

**帧时间对照**　使用 `--planet --site walk --headless --terrain-only --frames 120 --size 1120x720 --weather clear --hour 15.2 --planet-stats <csv>`，第二次增加 `--planet-play`。从各次 120 个 run 帧去掉前 20 帧，余下 100 帧取第 95 个有序样本。固定观察的整帧 / GPU p95 为 28.99 / 27.01 ms，第三人称地表静止时为 57.90 / 28.79 ms。原始数据见 `build/pc-flight.csv` 和 `build/pc-surface.csv`。视角、蒙皮网格生成和上传、可见物及 HUD 同时变化，差值不能单独归因于物理内核。输入与模拟解耦，本机全场景未达稳定 60 fps。此次在 DX12 离屏读取真实 GPU 画面，未测窗口连续手操、端到端显示延迟、CachyOS、Vulkan 运行时或新增接入层的 Sanitizer。

## Planet 顶点蒙皮与实机复测

代码候选 `be11a1e`。角色外观固定在一次地表会话内。[Model::bind](../game/character/model.cpp) 只在建立角色时对选中的身体、衣物和发型应用形变、焊接法线、重建 UV 切线与烘焙肤色材质。地表通过 `Frame::residentMeshes` 持有不可变网格，切换第一人称或收镜隐藏角色时仍然保留。恢复第三人称时沿用相同指针。局部玩家作为镜头主体整体提交，避免按未变形部件的包围盒剔除摆动肢体或影子。

当时的手腕和手指缓存已由下节的 GLB 动画图取代。当前 `Model::joints` 用父关节变换与局部 TRS 求 FK，应用逆绑定矩阵并写入预分配调色板。调色板已转换到 Z 向上的角色空间，使用到下一次求值之前。每个可见角色向帧数组追加 45 个矩阵，颜色、阴影和发丝绘制共用这个范围。

CPU `Model::evaluate` 仍提供完整顶点读回，保留无 motion 预览的最低点对齐。按本轮确认，CPU 法线和切线改用绑模空间焊接后逐顶点变换，原来关节附近按变形三角形重算的光照数据会变化。[CharacterSkinning](../tests/character_skinning.cpp) 在两份档案、站立、行走、蹲伏、游泳、攀爬和不对称 IK 姿态上逐顶点比较 CPU 输出与着色器数学公式。共 1,078,698 次比较，最大位置误差 9.889×10⁻⁷ m，法线和切线最小点积 0.999999702 和 0.999999762。此项对照在 CPU 执行，GPU 另用真实渲染验收。另测非法索引、非有限权重、调色板越界以及移动和切换视角时的常驻对象、主体与发丝提交。

### 复现与结果

```powershell
./build/dx12/omg_runtime.exe --planet --planet-play --site walk --headless --terrain-only `
    --frames 120 --size 1120x720 --weather clear --hour 15.2 --planet-stats build/skin.csv
./build/dx12/omg_runtime.exe --planet --planet-play --surface-replay hill --headless --terrain-only `
    --frames 58 --size 1120x720 --weather clear --hour 15.2 --planet-stats build/skin-walk.csv
```

同机 GTX 1050 Ti，DX12 Release，性能采样关闭验证层和回读。第一条与原站点一致，三次独立进程各取后 100 个 run 帧。p50 为中位数，p95 取排序第 95 项。第二条在同一星球把 58 步输入分配到 58 帧实际绘制，用于核对持续移动的上传量。单张 `--capture` 依旧直接绘制末姿态。

| walk 站点 | 整帧 p50 / p95 (ms) | GPU p50 / p95 (ms) | 骨骼 p50 / p95 (µs) |
| --- | ---: | ---: | ---: |
| 上轮 CPU 原始记录 | 43.36 / 57.90 | 28.09 / 28.79 | 未单列 |
| 本轮改动前复跑，开启额外帧剖析 | 43.49 / 52.30 | 28.37 / 29.16 | 未单列 |
| GPU 第 1 轮 | 29.15 / 30.71 | 27.63 / 28.53 | 4.55 / 8.3 |
| GPU 第 2 轮 | 28.60 / 29.93 | 27.42 / 28.52 | 4.30 / 7.7 |
| GPU 第 3 轮 | 29.06 / 30.70 | 27.59 / 28.38 | 5.10 / 8.4 |

对照日志为 `build/pc-surface.csv`、`skin-base.csv` 和 `skin-hands-{1,2,3}.csv`。首次构建 11 个网格，顶点和权重共上传 8,930,164 B，不含索引和材质。其后各帧 `skin_mesh_builds=0`、`skin_upload_bytes=0`、`palette_bytes=2880`。三轮后 100 帧的 `hud_builds` 和 `bed_builds` 均为零。HUD 按文字、模式、分辨率变化重建，水下床面按活动集更新缓存，未对两者做推测性改写。

**时延范围**　`joint_us` 计量 `Model::joints` 调用的墙钟时间，包含函数自身的缓存访问和可能的线程调度。三轮站点测试 p95 均低于 10 µs，采样期最大 11.7 µs。单独对非零步态和游泳混合姿态连续推进相位，每轮 10,000 次，三轮 p95 为 2.2 / 2.4 / 3.1 µs（本地 `build/skin-rig-check.cpp`、`build/skin-micro.txt`）。整帧时间仍有长尾，站点样本最大 395.5 ms。

**移动回放**　DX12 三轮 hill 回放各走 3.137 m，首帧后 57 帧均零角色网格重建、零角色顶点和权重上传，每帧调色板 2,880 B。骨骼平均每帧 6.30–6.71 µs，p95 为 10.7 / 11.8 / 10.1 µs，未达到每帧严格低于 10 µs 的上限。移动期间活动集从代次 2 变至 5，整帧 p50 为 24.97–25.95 ms，少数慢帧使 p95 达到 192.66–222.40 ms。这些慢帧的角色上传和 HUD、床面重建计数仍为零，尚未隔离其他成本。Vulkan 同一山坡 58 帧也通过上传量核对。统计见 `build/skin-summary.csv`，包括 `skin-handswalk.csv`、`skin-walk2.csv`、`skin-walk3.csv` 和 `skin-vk-hill.csv`。Vulkan 验证时还有其他任务在运行，不作性能对比。

**回归与画面**　Windows x64 Release 独立正序和乱序各 210/210，原 206 项无缺失。DX12 预设 19/19。两后端各 20 个 SPIR-V 模块通过 Vulkan 1.3 校验，Windows Vulkan 使用同一 GTX 1050 Ti 跑过核心和同步验证。DX12 调试层未报验证错误，仍有原清屏优化值提示。复用本章截图命令，把输出目录改为 `build/planet-skinning-captures/`。逐张查看 hill、swim、dive、jump、crouch、mantle、push、arm、wade、before 十张 PNG。坡地和站立投影衔接，起跳时阴影与抬腿姿态相符，屈膝、攀箱、推箱和水中动作未见关节撕裂、爆点、光照反转或头发分离。收镜图中靴子被草遮挡。截图只能验证可见部分，未做逐像素阴影误差量测、窗口手操、Linux 或本轮 Sanitizer 验证。

## 五个容易出错的地方

1. **折痕死锁**。交替投影到两堵墙会反复引入入墙分量。保留第一法线，第二面约束到交线。先用支承平面排除共面切向运动，防止内部边抢先命中。
2. **阶梯卡脚或借台阶爬陡坡**。胶囊圆头的法线可能比踏面更陡，也可能把超高浅坎变成缓坡。必须验证真实踏面、净空、有效前进距离和支撑，起跳时禁用吸附和自动抬脚。
3. **蹲起穿顶**。只查脚底看不到梁，沿高度差扫完整的短胶囊，阻挡时保留原姿态。
4. **千万米抖动**。禁止把世界位置先转 float 再相减。接地竖速不能从上一帧旧切平面直接投到新轴。
5. **缺块掉穿**。即便主路径有覆盖，抬脚、头顶或下探仍可能越界。任何必要路径缺块都要撤销整步并折叠两帧。

## 复现

以下为项目已有 Linux 预设的构建入口，需先满足仓库依赖。

```bash
targets="omg_planet_character_tests omg_presentation_tests omg_xiangzhou_character_tests omg_xiangzhou_profile_tests omg_gltf_character_tests omg_coupling_tests omg_locomotion_tests omg_character_tests omg_physics_tests omg_rigid_tests omg_streaming_tests omg_island_tests omg_home_tests omg_planet_tests"
filter='CharacterSkinning|PlanetCharacter|PlanetStreaming|CharacterPresentation|CharacterCoupling|CharacterLocomotion|CharacterKernel|Physics|Interior|PlanetTerrain|^xiangzhou\.(character|profile)$|^gltf_character$'
cmake --preset release
cmake --build --preset release --target $targets omg_character_bench
ctest --preset release --no-tests=error -R "$filter"
ctest --preset release --no-tests=error -R "$filter" --schedule-random --repeat until-fail:2
./build/release/omg_character_tests --gtest_shuffle --gtest_repeat=5 --gtest_random_seed=7913
./build/release/omg_locomotion_tests --gtest_shuffle --gtest_repeat=5 --gtest_random_seed=8271
./build/release/omg_coupling_tests --gtest_shuffle --gtest_repeat=5 --gtest_random_seed=9531
./build/release/omg_character_bench build/character-samples.csv
./build/release/omg_character_bench --locomotion build/locomotion-samples.csv
./build/release/omg_character_bench --coupling build/coupling-samples.csv
./build/release/omg_presentation_tests --gtest_shuffle --gtest_repeat=3 --gtest_random_seed=9721
./build/release/omg_character_bench --presentation build/presentation-samples.csv
cmake --preset asan
cmake --build --preset asan --target $targets
ctest --preset asan --no-tests=error -R "$filter"
```

**Stage 1 本机复测与共用构建限制**　候选 `00a1c15` 使用 MSVC Hostx86 编译器生成 x64 程序。独立 QA 在 `build/char-r86` 执行上述 CTest 正则，122/122，通过基线名称比对（原 107 项全部保留，新增 15 项）。角色乱序种子 7913–7917 共 75/75。全组随机顺序、每项重复两次，244/244。MSVC ASan 在 `build/char-a86` 全组 122/122。原始证据为本地 `build/char-qa.xml`、`build/char-qa-character.xml`、`build/char-shuffled.log`、`build/char-asan.xml`。

Windows 室内测试用本地强制包含的 `mkdtemp` 兼容头。最终 Release 全部按优化配置编译。ASan 为 Release 加 `/fsanitize=address /Z7`，同设置重编 GoogleTest，禁用 vector 和 string 容器注解，外围第三方库复用预编译包。`home_tour.cpp` 在 ASan 配置单独使用 `/Od` 以避开编译器内部错误。上述四阶段内核测试未实跑 CachyOS / Clang、其他 CPU 架构、TSan、游戏交互或渲染。星球运行时另有 DX12 验收记录。各阶段基准只衡量单个角色和各自指定的场景。

## Planet 无级步速与 GLB 播放

代码候选 `f2b0a4d`。基于 `c1e8ca1` 之后已经交付的双后端顶点蒙皮，沿用颜色、阴影、发丝共用调色板及独立权重缓冲。该版本移除了运行时用三角函数生成摆臂和腿部动作的逻辑。玩家移动、载具和地表物理仍然只由控制器提交。模型上的动作来自 [15 条标准 GLB 片段](../assets/character/animations/locomotion.glb)，外部库优先级、骨骼映射、同步相位、淡入淡出及后处理 IK 详见[动画与替换指南](CHARACTER_ANIMATION.md)。

滚轮在输入帧消费一次，巡航目标在多次补步和零固定步帧之间保留。Shift 只临时覆盖陆地直立速度，蹲行和游泳水平推力按巡航值除以 3.50 缩放，涉水仍受浸没阻力和水流影响。下潜和上浮保留竖直推力。HUD 的 PACE 表示巡航设定，受阻、坡度和水流会使实际速度与读数不同。状态、视角、分辨率或百分之一米每秒的显示值改变时才重建 HUD。动画图使用扣除平台接触点速度后的实际切向速度。

### Windows Release 实测

- MSVC 19.52、Ninja、GTX 1050 Ti、驱动 560.94。独立 CTest 及乱序各 223/223，含原有 210 项、11 项 CharacterAnimationClip 和 2 项调速回归。DX12 预设 19/19。结果见 `build/anim-qa-results.txt`、`build/anim-qa.xml`、`build/anim-final-dx.log`。
- 两个后端各 20 个 SPIR-V 模块通过 Vulkan 1.3 目标校验与 SHA-256 核对。Vulkan 核心和同步验证开启，真实山坡回放 58 帧。DX12 调试层开启截屏，未报验证错误，保留已有清屏优化值不符的性能警告。见 `build/anim-spirv.log` 和 `build/anim-vk-hill.log`。
- CPU 读回与着色器数学公式在 1,078,698 个顶点上最大位置差 2.666×10⁻⁷ m，法线、切线最小点积依次为 0.999999702 和 0.999999762。该测试在 CPU 对照公式，未回读顶点着色器输出。锁脚支撑期在平面、20 级阶梯、斜坡、旋转甲板的 p95 分别为 0.000198、0.000286、0.000252、0.001679 mm，满权重时另外对照了最终调色板的踝关节矩阵。量测点为绑定脚底参考点，不等于整片鞋底所有顶点。
- `omg_character_bench --presentation` 三轮各预热 600、采样 3,000 帧。借阅、相机与动画驱动 p95 为 14.3 / 13.2 / 14.8 µs，PMR 和进程 new 均为 0，Release 无调试 CRT 探针。该微基准不含模型最终调色板，见 `build/anim-driver.log`。
- 重新烘焙后用 Khronos glTF Validator 2.0.0-dev.3.10 实测 0 错误、0 警告、13 条空叶节点提示。覆盖合成 Mixamo 命名、旋转父节点、厘米制及不同骨长的外部 GLB。未验证任意第三方真人动捕的美术质量、窗口手操、CachyOS 或本轮 Sanitizer。

### DX12 离屏截图

对以下每个文件名去掉扩展名代入 `$case`。在仓库根目录执行，先创建输出目录。所有画面都来自同一个 Planet 会话入口。

```powershell
$dir = "build/planet-animation-captures"
New-Item -ItemType Directory -Force -Path $dir
foreach ($case in "walk_slow","jog","sprint","hill","crouch","jump","mantle","swim","dive","push","arm") {
    ./build/dx12/omg_runtime.exe --planet --planet-play --terrain-only --surface-replay $case --headless `
        --frames 1 --size 1120x720 --weather clear --hour 15.2 --validation --capture "$dir/$case.png"
}
```

| PNG | 逐图观察与回放记录 |
| --- | --- |
| walk_slow.png | 1.00 WALK，短步、双足及贴地影子可见。 |
| jog.png | 3.25 JOG，屈肘，后脚抬起，长发覆盖背部。 |
| sprint.png | 6.00 SPRINT，刻度满格，躯干前倾，手脚轮廓连续。 |
| hill.png | 横坡移动 3.137 m，双脚高度随坡变化，长发和阴影没有明显脱离。 |
| crouch.png | 蹲伏屈膝，发梢顺背，近侧脚贴草地，远脚部分遮挡。 |
| jump.png | 屈膝腾空，投影与身体离地高度相符。 |
| mantle.png | 前脚位于橙色箱盖，后腿抬起，躯干前倾。 |
| swim.png | 手臂划出水面，肩背与海面相交，水下部分被水面遮挡。 |
| dive.png | 身体俯游，长发贴背，未再看到发梢穿过上衣，海床可见。 |
| push.png | 32 次冲量，箱体移动 2.3992 m，缩短前方步幅后鞋尖可见。未实现手掌贴箱约束。 |
| arm.png | 镜臂由 4.15 m 缩到 3.5406 m，草遮挡靴子，未见近裁面破口或黑屏。 |

上述帧未见明显爆点、撕裂和法线翻转。单张终帧不能证明整个连续动作的每像素接触。文件散列和回放结果见同目录 `shots.csv`。

### 同站点性能与并发负载

使用前节命令，输出改为 `build/anim-walk-{1,2,3}.csv` 和 `build/anim-hill.csv`。DX12 离屏 1120×720、clear、15.2，关闭截图和验证，每轮 120 个 run 帧，去掉前 20 个。p50 使用中位数，p95 取第 95 个有序样本。三轮均为第三人称静止站点，单独用 hill 检查持续移动。此次机器有其他 3D 程序同时运行，历史数据与本轮的 GPU 负载不相同。

| 站点版本 | 整帧 p50 / p95 ms | GPU p50 / p95 ms | 角色 CPU p50 / p95 µs |
| --- | ---: | ---: | ---: |
| 历史 CPU 蒙皮，pc-surface | 43.36 / 57.90 | 28.09 / 28.79 | 未单计 |
| 当前 GPU 蒙皮，第 1 轮 | 52.64 / 349.83 | 50.92 / 73.63 | 33.70 / 48.70 |
| 第 2 轮 | 52.34 / 76.00 | 49.78 / 52.66 | 39.05 / 60.10 |
| 第 3 轮 | 50.68 / 72.73 | 49.07 / 69.78 | 38.05 / 50.90 |
| 追加对照，CPU 重建 | 90.25 / 382.86 | 58.87 / 86.43 | 20126.65 / 28255.50 |
| 追加对照，正式 GPU 路径 | 55.80 / 331.97 | 53.91 / 85.64 | 38.45 / 48.10 |

`animation_ik_fk_us` 记录驱动器采样、混合和 IK 加上求调色板的墙钟时间，不含 GPU 执行。三轮只计 `Model::joints` 的 p95 为 10.5 / 10.5 / 10.7 µs。300 个采样帧及 DX12、Vulkan 山坡回放首帧后各 57 帧均无角色网格重建或顶点、权重上传，每帧调色板 2,880 B。站点 HUD 与床面重建计数也为零。DX12 山坡整帧 p50 / p95 为 46.39 / 406.59 ms，GPU 为 44.47 / 46.70 ms，角色 CPU 为 46.10 / 104.40 µs。

追加对照仅在构建目录复制 Planet 的绘制源文件，改用相同的混合姿态调用 `Model::evaluate` 并每帧生成 11 份新网格，链接其他相同目标文件。测得前述约 28 ms 的角色 CPU 尾延迟，正式版已移除这部分工作。对照程序的 CPU 耗时包含网格重建，不含 RHI 上传。CPU 路径输出普通静态顶点，其上传计入通用 `uploads`，不能用蒙皮流计数判断该对照的上传量。两轮启动前 nvidia-smi 分别记录 GPU 使用率 43% 和 74%，无法严格控制其他程序。当前整帧没有复现历史 29–33 ms 目标。数百毫秒的尖峰远大于角色求值及 GPU 计时，尚未隔离剩余成本。原始记录见 `build/anim-ab-{cpu,gpu}.csv`、`build/anim-ab-*-util.log` 及汇总 `build/anim-summary.csv`。
