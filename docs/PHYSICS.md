# OMG 大世界刚体架构

**决策**　先建立可跑的数值对照组，保留同一组夹具逐步替换宽相、接触几何和调度器。优先守住两个约束：未就绪的地表不能被当成空地，渲染原点迁移不能改变物理轨迹。物理采用米、千克、秒、弧度和右手系。

**当前交付**　`omg_physics` 提供 [P1 球体对照组](../engine/physics/sphere_island.hpp)、[通用刚体](../engine/physics/rigid_world.hpp) 及 [P3 分块静态场景](../engine/physics/static_stream.hpp)。保留 P1 的 60 Hz 4×2，通用世界默认 60 Hz 1×8。已通过独立无头用例接入真实地形租约，未改玩家移动或将新刚体接入游戏呈现循环。下面的数据流包含 P4 多岛规划。

## 1　从区块到可见位姿

```mermaid
flowchart TD
    A["资源所有者 · TileStream.active / 建筑快照"] -->|不可变租约、代次| B["后台任务 · P3 烘焙区块 BVH"]
    B --> C["资源所有者 · 验收并封存命令写页"]
    C -->|固定步间隙交换| D["模拟所有者 · 只读静态表"]
    E["世界 / ECS · Stable ID、double 位姿、活动层级"] --> F["模拟所有者 · 步前变更和唤醒"]
    F --> G["动态宽相 · 扫掠包围盒、邻块覆盖"]
    D --> G
    G --> H["稳定配对、连通分量与局部帧"]
    H --> I["岛工作区 · float 接触和子步冲量"]
    I --> J{"完整扫掠覆盖已就绪？"}
    J -->|否| K["撤销候选岛、请求缺块、保持前态"]
    J -->|是| L["提交 double 位移增量、缓存、事件"]
    L --> M["渲染只读 · 前后位姿、alpha"]
    K --> M
    L -->|按 tick 与 ID 合并| E
```

| 所有者 | 数据、写入时机与跨模块契约 |
|---|---|
| Runtime / 世界模拟 | [FrameClock](../engine/core/frame_clock.hpp) 已给出 fixedSteps、fixedDelta 和 alpha。按 [Runtime](../game/runtime/runtime.cpp) 现有固定步循环的模式在所属会话接入。暂停、挂起不推进，默认最多补 8 步，丢弃时间单记。ECS 的 Entity 是本域代际句柄，持久 BodyId 由世界分配，绑定表步间增删，禁止在 Registry::each 中改结构。 |
| 地形与室内生产者 | [TileStream](../engine/streaming/tiles.hpp) 只在所有者线程读取 active()，uploads() 不能提供物理覆盖。使用同一 Patch 的 stitch、Terrain::collision 和 mesh.indices，保留桥上、桥下与室内楼层，和 [raycast](../engine/terrain/collision.cpp) 对照。建筑生成器负责有效凸体、门轴与接缝。 |
| 物理所有者 | 每个活动刚体只有一份权威状态。步前消费变更，锁定只读环境，独占写入各岛暂存区，屏障后提交。P1 同线程 sample() 返回值。P4 渲染线程持有不可变快照租约，释放前禁止复用该页。物理事件排队到步后，禁止回调期间修改世界。 |
| 玩家移动 | [interior_motion](../engine/physics/interior_motion.hpp) 仍按建筑局部 XY、Z 向上执行 walk、canStand、doorClear。P3 由会话将同一门扇及把手的起止角提供给运动学碰撞体，先扫门再移动人。角色位姿只能由控制器写入，刚体接触产生下一步的推力请求，避免双重积分。 |
| 内存与任务 | P1 所有数组构造时从借用的 PMR 分配，资源活得比岛长。[CountingResource](../engine/memory/counting_resource.hpp) 用于测量。P3 后台烘焙使用 TaskSystem，不允许工作线程等待同池任务。P4 步进复用预驻留工人和工作页，逐岛调用现有 submit 会带入任务分配与队列锁。 |

停止时先停止发新请求和封页，取消未执行的烘焙，排空运行中的任务与读者，再释放 BVH、岛、内存资源和任务池。不可变烘焙产物构造失败只上报错误，当前可读版本仍归原租约持有。新覆盖若已切换，旧版本只能供旧读者使用。

## 2　可直接运行的数字基线

```cpp
// In the simulation owner. Build the island and bind both callbacks once.
omg::FrameClock clock(omg::physics::SphereIsland::fixedDelta);
const auto timing = clock.advance(realSeconds, suspended);
for (unsigned tick = 0; tick < timing.fixedSteps; ++tick) {
    const auto r = island.step(environment);
    if (r.status == omg::physics::StepStatus::waitingForCoverage)
        requestMissingCells(); // ownership stays with the current island
}
const auto pose = island.sample(index, timing.alpha);
```

- **精度**　P1 位置权威值是 `glm::dvec3`。球对使用 `vec3(xB64 - xA64) + (dB32 - dA32)`，平面对先以 double 投影锚点差。速度、角速度、位移、转动和冲量为 float。提交执行 `x64 += dvec3(d32)`。sample 用双精度位置差插值、四元数 slerp，代价是约一个物理步的呈现延迟。换原点只改变读取变换，传送和冻结将上一帧折叠到当前帧。
- **存储**　[实现](../engine/physics/sphere_island.cpp) 在构造时按非零 ID 排序，0 槽代表静态面。半径、逆质量、逆惯量、速度和角速度分列存储，前后 Pose 为连续快照。对照宽相枚举每子步 n(n+1)/2 对，接触按索引对自然有序。持久缓存加两个预留同上限的线性接触缓冲，按子步交替复用，只在整步成功后交换缓存。O(n²) 空间限于对照组。
- **球体物性**　均质球惯量为 2mr²/5，切向有效逆质量为 3.5(1/mA+1/mB)。累积法向冲量非负，切向试冲量落在 μs λn 圆盘内则粘着，否则投影到 μd λn。法线变化超过阈值时抛弃旧冲量，否则旧切向量重投影。入射速度超过 0.5 m/s 才恢复，阻尼按 1/(1+h·阻尼率) 处理。
- **时间**　每步 1/60 s，4 个子步，每子步重建接触并做 2 轮投影顺序冲量。半隐式更新速度，以 0.5 mm 接触带和 1.5% 穿透速度偏置消除重叠。该参数在 8 层球堆有证据，不外推到箱堆或关节。当前属于顺序冲量基线，尚未实现 Soft TGS 或 XPBD。
- **提交**　每子步以位置采样重力。静态平面即将撞击时，按 `gap / -vn` 先漂移到面，再用冲量后的速度走剩余时间。覆盖回调读取每段的双精度起终点与半径。任何一段 pending 都撤销整步候选，速度、自旋和原缓存不变，冻结时间不累积为补步债务。该分段只解决对单静态面的预测，球球仍离散，多个相互影响的 TOI 尚未排序。
- **错误与预算**　非法形状、重复 ID、非有限重力、非法索引、完全重合且无法确定法线的球心显式失败。环境查询需预先绑定、无分配、无副作用。正常步进不增长容器，异常诊断不属于正常路径。PMR 计数只覆盖指定资源。

## 3　通用刚体与静态场景

### 时序与读取

```cpp
using namespace omg::physics::rigid;
const Schedule schedule{1. / 60, 1, 8};
omg::FrameClock clock(schedule.fixedDelta);
World world(513, {1024, 2048, 6144, 1024});
world.configure(schedule);
world.create({1, {{Box{{36, 10, .5f}}}}, {{0, 0, -.5}}, {}, {}, Motion::fixed});
world.create({2, {{Capsule{.25f, .5f}}}, {{0, 0, 2}}});
const Gravity gravity(glm::vec3(0, 0, -9.81f));
const CoverageQuery resident = [](const omg::physics::Sweep &) {
    return omg::physics::Coverage::ready; // fully resident test scene
};
std::array<omg::physics::Pose, 2> poses;
auto advance = [&](double elapsed) -> Result {
    const auto timing = clock.advance(elapsed);
    Result result{Status::advanced};
    for (unsigned tick = 0; tick < timing.fixedSteps; ++tick) {
        result = world.step(gravity, resident);
        if (result.status != Status::advanced)
            return result;
    }
    world.snapshot().interpolate(timing.alpha, poses);
    return result;
};
```

**相机旋转与鼠标输入在渲染帧零延迟直通，仅物理位姿按 alpha 插值。** 直通指渲染时使用本帧输入，不额外等待物理 tick。相机跟随点可取插值后的物理位置。渲染接入方按 `FrameClock::advance` 的 fixedSteps 调用 step，按 alpha 读取一次整批 double 差值与四元数 slerp。切换频率时同步时钟与物理配置。120 Hz 的物理采样间距约 8.33 ms，60 Hz 约 16.67 ms。当前只有批量接口和时钟夹具，未在窗口中测量输入延迟。

[World](../engine/physics/rigid_world.hpp) 的 snapshot、contacts、triggers 均返回同一所有者线程借用的只读视图。按 BodyId 升序读取，批量插值统一检查 alpha 和目标大小。调用方在下一次写操作前消费或复制。运动学体由给定线速度和角速度驱动且不受反冲。成员变化只在步间进行，BodyHandle 复用 ResourceStore 的所有者和代际。销毁清退该槽的代理、流形与触发记录，稳定 ID 可重新创建，旧句柄仍然失效。

### 几何、局部帧与宽相

- [几何](../engine/physics/rigid_geometry.hpp) 的 Ball、Box、Capsule 分别使用半径、半尺寸和沿本地 Z 的半段长加两端半球。ConvexHull 接受 4–32 个顶点，面朝外逆时针，闭合且共面多边形已合并。构造时验证拓扑和几何。胶囊分解为圆柱与两个半球，凸包用四面体积分求一阶、二阶矩。复合体按各子件密度、旋转和平行轴定理合成惯量，重叠部分质量相加。传入的 pose.center 表示组装后的质心。子步更新世界逆惯量 R·I⁻¹·Rᵀ。
- 世界状态使用 double 中心及世界朝向。在 LocalFrame 轴系内取整组中心范围的中点作锚点，覆盖 ±256 m 期间保持不变。换帧或越出后重新选点，单轴跨度超过 512 m 时显式失败。双精度减去锚点后才转 float。当前每个 World 是单个有界组。位置增量、速度、角速度、转动矩阵和逆惯量分列连续，碰撞和约束只在局部 float 中执行。提交时位置仅加 `axes * dvec3(dx)`。换轴先将旧二维冲量展开成向量，和法线一起转入新基底并重投影，锚点仍在物体局部空间。Gravity 区分匀强和向心场，场配置只在构造时验证，行星中心无方向显式失败。
- [DynamicTree](../engine/physics/dynamic_tree.cpp) 使用 2N−1 个平坦节点，目前同树容纳静态、动态、运动学代理。紧界含接触带，胖界另加裕量及 `(|v| + |ω|r) × fixedDelta`。紧界未越出胖界只更新紧界。叶对二次比较紧界，遍历按最低公共祖先唯一产出，再按稳定 ID 对排序。最坏候选仍为平方级。双方掩码同时许可才进入窄相。单向碎片从核心接收速度影响，核心一侧响应为零，碎片无法向两个核心传递冲量。P2 尚不建岛。
- [窄相](../engine/physics/rigid_collision.cpp) 对球与胶囊使用线段最近点，对多面体使用面轴、边叉积 SAT 和参考面裁剪，同向箱有解析路径。单一凸接触多边形按对角线两侧最远点选最大面积四边形。复合体多子件的离散接触集合以保留最深点和增大覆盖面积为准，增量压缩到每体对四点，不保证枚举全部子件组合后的全局最优。重合圆形核心无唯一法线时显式失败。

### 约束、存储和提交

1. [World::step](../engine/physics/rigid_world.cpp) 每个固定步从已提交起点按预测整步扫掠包围盒更新动态树并配对一次。每子步积分外力，持续贴合时直接从局部锚点更新力臂、法向雅可比与分离量。新候选、转动过大、特征分离或滑出容差时再做窄相。按有序 ID、子件、特征、局部锚点与法线匹配旧流形。无共享动态端点时逐接触块连续执行热启动、迭代和写回。仅持续支撑沿用冲量并按新旧 h 比缩放。法向入射速度超过 0.5 m/s 时单独计算恢复目标，与穿透修正取较大值，不叠加能量。撞击行的支撑与切向缓存写零。
2. [速度求解器](../engine/physics/rigid_solver.cpp) 将相对的支撑点组成双行互补问题，近奇异或单点采用标量投影。硬接触每子步采用 0.8% 穿透偏置。可通过 `configure(schedule, Spring{k,c})` 启用柔性法向行，γ=1/[h(c+hk)]、β=hk/(c+hk)，分母增加 γ、残差减去 γλ，法向累计冲量非负。切向按整个支承面在中心求解二维有效质量，抗扭冲量除以接触半径后与平动共用静锥预算，超限投影到动锥。切向缓存按支撑力分摊回各点。迭代数是上限，只有整轮所有冲量精确不变才提前退出。
3. 候选对、接触点、行、事件各有独立的预分配 PMR 连续页，以活动计数 O(1) 复位。Budget.rows 每点预留三标量的预算，切向在面内合并。跨帧流形加两张候选页，事件采用提交页和写页。触发器按子步、ID 对记录每次重叠，不施加冲量。容量不足返回 insufficientCapacity 与到达首个失败阶段的精确需求，步间 reserve 后整步重试。构造新页全部成功后才替换旧页。
4. 步进不向动态树写入试探子步姿态，外部只能读取已提交的位姿和事件。缺块折叠渲染前后帧，插值在任意 alpha 静止，不补算冻结时间。容量不足与 TOI 耗尽保持完整旧快照。球心在斜面凸包内部且投影越过面边界时，按最小穿透支承面及最近边界点生成接触。

### Phase 3 静态覆盖与固定步

**实际入口**　[static_chunk.hpp](../engine/physics/static_chunk.hpp) 定义烘焙产物、三角形与世界射线。[static_stream.hpp](../engine/physics/static_stream.hpp) 提供 `PagePair`、`StaticTable`、`StaticView` 和查询状态。[rigid_world.hpp](../engine/physics/rigid_world.hpp) 增加 `World::step(const Gravity&, const StaticView&)`。旧覆盖回调仍供 P2 夹具使用。两条路径共用求解器与 TOI 预算。

```cpp
// Owner thread: source is an immutable snapshot, in world metres.
using namespace omg::physics::rigid;
StaticTable table(Grid{{-8,-8,-8},16,{1,1,1}}, 64);
PagePair pages(64);
const std::array source{WorldTriangle{{-4,-4,0},{4,-4,0},{0,4,0},1}};
const auto floor = cook({1,100},1,LocalFrame{},source); // run on a worker before sealing
const std::array<Command,1> commands{Mount{{0,1},floor}};
const Publish publication = seal(pages,{1,1,commands});
if (publication == Publish::accepted) {
    // Simulation barrier; consume no earlier than tick 1.
    const auto status = commit(table,pages,1);
    if (status == Commit::applied) {
        const auto view = table.view();
        const RayResult ray = cast(view,{{0,0,2},{0,0,-1},4});
        const Result trial = world.step(gravity,view);
    }
}
```

1. **资源与生产者**　地形必须在资源所有者线程调用 [ActiveTerrain::capture](../engine/physics/terrain_cook.cpp)，只查 `TileStream::active()`。尚在 uploads 中的请求不可捕获。工作线程借不可变租约，按原 stitch、collision 与 mesh.indices 烘焙，使用 `planet::Tangent` 和 `PlanetFrame` 定位。所有者封页前调用 `current(stream)` 确认输入仍有效。建筑按真实楼板、桥面、墙体输出世界三角形，跨常规单元的源几何由生产者按格切分，不能把整幢建筑重复塞入不相交的格子。烘焙拒绝空几何、非有限数据、退化面和重复特征。区块要求非零几何修订号。
2. **四路树**　[烘焙器](../engine/physics/static_chunk.cpp) 沿最大跨度轴按质心和稳定特征划分，节点连续，三个轴各存四个子界。大跨度几何按子树重新选取双精度中心。子界包含射线参考的边界裕量，向外取整到 float。三角形叶保留区块局部 double 起点与边，避免大瓦片射线被单精度量化。动态接触转到刚体附近的 float 局部系。当前划分的是树和局部坐标，没有把单个超大三角形重新三角化，远景巨面不在近场接触精度测量范围内。
3. **封页与挂卸**　单资源生产者按 epoch 与 applyTick 封存整批命令。free → writing → sealed → reading → free，release 发布、acquire 获取，页持有租约。busy 时保留源批次，superseded 时丢弃过时代次，insufficientCapacity 在提交前显式报告。物理所有者只在固定步间隙消费。提交先取得读者屏障，再校验代次、几何归属、整组 LOD 与退休空间。旧视图未退出、时机未到、退休队列暂满时分别返回 readersActive、deferred、retirementFull，原页保留重试。常规槽摘除 O(1)，K 条命令 O(K)，球面另更新深度至多 24 的祖先路径。资源线程调用 `table.reclaim()` 释放退休租约，物理线程不构树、不做最后一次大对象释放。关闭前停止生产、排空任务和借用视图、回收退休页，最后析构表。
4. **空间与查询**　Grid 以最小角为原点，用 [splitPosition](../engine/world/coordinates.hpp) 取扫掠闭区间，线性槽为 x + nx·(y + ny·z)。PlanetCover 在建表时传入可挂载 Patch 目录，用行星方向张成的闭锥保守覆盖六个面。父子替换须整批完成。射线先验证有限原点、非零有限方向及非负有限最大距离。按进入距离查询单元和节点。最近命中之前或同距离有未知区间即返回 Pending，整段已知且未命中才是 Miss。等距按对象和特征确定顺序。网格外部仍是 Pending，未登记格键用 face=UINT32_MAX，x/y/level 保存格坐标 x/y/z 的有符号位模式。
5. **事务与静态接触**　预测检查包含平移、重力位移界、几何包围半径和接触带。每段实际漂移再查覆盖，撞击改变速度后重新检查。缺块时冻结整个 World，将 previous 折叠到 current，保留已提交速度，清退过期静态支撑。epoch 改变时当前实现保守失效整组静态缓存，新接触还按 geometryRevision、对象、部件和特征匹配。[流送接触](../engine/physics/stream_contacts.cpp) 合并同位置同法线的共享点，球面对同一支承平面保留最近特征，楼层按真实高度参与检测。每体静态支撑最多四点。动态、运动学与流送接触在同一迭代中求解。独立的 `Motion::fixed` 小型凸体仍可放入动态索引。门扇可通过 `Motion::kinematic`、角速度和偏心子件描述，玩家控制器依然使用原有 `interior_motion`。
6. **选择性 CCD**　[事件循环](../engine/physics/world_toi.cpp) 先解离散初始重叠。显式 `Body::continuous` 或相对位移加旋转弧长超过最小半厚度时启用扫掠。动态候选先用整步树识别相对运动，再对被选中的体按新速度重查其余代理，避免反弹时沿用旧候选。动态重查成本与选中体数量及总刚体数的乘积相关。静态访问使用覆盖表与四路树。按时间、有序体对、几何特征及子件比较最早事件，全组推进至命中，解硬冲量，再处理剩余时间。撞击冲量不写入支撑热启动。旋转扫掠使用角速度运动路径和支撑点曲率界，覆盖先离开再接近的情况。
7. **失败与重试**　`Schedule::toiBudget` 默认 4，跨整个固定步计数。需要第 5 次事件或单次保守推进 64 次仍未收敛时，返回 `Status::ccdBudgetExhausted`，调用方按更细固定步重试同一段时间。原位姿、速度、缓存、触发记录都不提交。几何收敛带为 2 µm。容量不足仍返回 `insufficientCapacity` 与需求。工作页、树节点和事件页均在步外预留。

### 多岛调度与扩展（P4 设计草案）

```cpp
// P4 algorithm sketch. All page sizes are fixed before dispatch.
for (auto island : islandsByMinimumId) {
    auto trial = beginTrial(island, workerPage);
    if (coverage(trial.sweptBounds(), view) == Coverage::pending) {
        freezeAndRequest(island);
        continue;
    }
    for (unsigned s = 0; s < substeps; ++s) {
        trial.integrateForces(field, h);
        trial.refreshAnchorsAndNewPairs(view, h);
        trial.warmStart();
        for (unsigned pass = 0; pass < iterations; ++pass)
            trial.solveColoredRows(h);
        trial.advanceWithSelectedTOI(view, h);
    }
    if (coverage(trial.path(), view) == Coverage::pending)
        freezeAndRequest(island);
    else
        commitDeltasAndEvents(trial);
}
```

- **多岛与关节**　P4 在单组解算验证后按稳定键建岛，跨岛的新对必须合并并重算受影响的候选。长链超出单帧精度时需要更细的锚点，不能切断约束。车辆悬挂先用标量行，缩减坐标树按稳定根与关节拓扑独占自由度，只向接触行提供有效质量和冲量响应。
- **移动空间**　行星适配器复用 [PlanetFrame / Tangent](../engine/planet/coordinates.hpp)。载具内部的 LocalGrid 保存局部帧、线速度、角速度、线加速度和角加速度。进入时减车体线速度和 ω×r，再转轴。加速度减原点加速度、2ω×v、ω×(ω×r) 和角加速度叉乘 r。退出做逆变换，跨门槛保持世界速度连续。
- **岛与并行**　以动态双向约束并查集建岛，静态地面不能把整座城连成一岛。根取最小 ID，约束按稳定键排序。睡眠候选要求全岛连续 0.5 s 满足 |v| < 0.01 m/s、|ω| < 0.02 rad/s 且支承稳定。睡眠只保留代理和依赖索引。触碰、外力、运动学支承变化、重力或几何版本变化唤醒。P4 使用预分配工作索引、无共享写集和分批屏障，无锁性需在目标平台验证原子类型。大岛按固定顺序贪心着色，同色不共享可写体，颜色之间屏障。四路或八路约束按同色打包法线分量、有效质量、冲量和索引，标量尾部保持顺序，指令集按能力探测。
- **内存**　P4 持久页保存形状、代理、睡眠和跨帧流形。每工人预留对齐线性区，按计数前缀和划出候选对、岛索引、约束行和事件，平凡元素按游标 O(1) 复位。预检失败发布容量需求、保持上个快照，由所有者步外扩容重试。禁止隐式上游堆分配、截断对数或在同一步内部分提交后才报告不足。
- **活动泡**　复用 [Fidelity 和 Schedule](../engine/world/fidelity.hpp) 的单所有者原则。初始实验半径 128 m 内完整模拟、128–512 m 运动学或降频、之外退还世界层，20 m 滞回，按速度扩大预取距离。玩家、在途碰撞和整条受约束链提升到最高所需层级。脱水保存稳定 ID、权威位姿、速度、形状版本和 tick，恢复先对齐世界时间并等待覆盖，绝不双写或补算冻结期自由落体。

## 4　分阶段验收

每阶段保留前一阶段夹具。下列预算是首轮工程目标，固定 Release、同一 CPU、同编译选项、无渲染、预热 600 步再取 3,000 步，独立运行三轮，按每轮 p95 验收，另记 p50、最大值、候选数、接触数、堆分配数。时间指单个固定步的墙钟微秒，120 Hz 档每步模拟 1/120 s，单列的提交或查询另计。P4 是计划，给出的 CTest 名为届时需要提供的独立入口。

| 阶段与独立夹具 | 正确性与稳定性门槛 | 平移、流送与调度门槛 | p95 预算 |
|---|---|---|---|
| **P1** `Physics.*` 球、平面、重力、插值 | 60 步自由落体符合半隐式离散解，误差 ≤ 20 µm。8 层等质量球堆 3,600 步，最后 3,000 步峰值穿透 < 0.5 mm、速度 < 2 mm/s，每步 32 次持续接触。12 m/s 正撞无提前悬停。 | 平移 10⁷ m 且逆序创建后高度差 < 10 µm。邻块回调缺失 600 步无漂移，恢复只推进一次。入射和出射分别缺块均回滚。 | 64 球、8 堆、单线程 ≤ 200 µs，步内分配 0 |
| **P2** `PhysicsRigid.*` 箱、胶囊、凸体、动态树、持久流形 | 10 万组固定种子代理对照全配对，漏检 0。10 层 1 m 箱堆 60 s，末 10 s 穿透 < 1 mm、质心漂移 < 2 mm。斜面静滑临界角误差 < 1°。 | 10⁷ m 下平移与换局部帧 1,000 次，接触点偏差 < 0.1 mm。模拟卸载时整岛位移 0，删除并复用槽位 1 万次无幽灵冲量。 | 单线程 512 活动物体、约 1,024 接触点 ≤ 1,500 µs，容量溢出无部分提交 |
| **P3** `PhysicsStreaming.*` 真实瓦片、建筑、流送与选择性 CCD | 缝合三角面 10 万射线与现有 raycast 对照，命中距离误差 < 0.5 mm。100 m/s、半径 1 cm 穿过 2 cm 厚墙的 1 万次试验漏撞 0。跨缝 8 层箱堆稳态穿透 < 1 mm。 | 10⁷ m 锚点，跨面、跨 LOD、负坐标和楼层。受控任务乱序、取消、晚到与重挂 10,000 轮，未就绪时下落 0，重复接触 0。相同生效 tick 的事件摘要一致。 | 单线程 256 体、64 块、16 个 CCD 体 ≤ 1,800 µs，另测 64 条挂卸提交 ≤ 100 µs |
| **P4** `PhysicsIslands.*` 休眠、并行、活动泡、移动空间 | 1/2/4 工人同构建 1 万步状态和事件逐步一致。20 层箱堆、单大岛彩色批次稳态穿透 < 2 mm，静止 2 s 后 ≥ 95% 休眠，支承变更一固定步内唤醒或冻结。 | 在 10⁷ m 坐标经历 1,000 次活动泡、移动空间进出，静止相对误差 < 1 mm，速度跳变 < 1 mm/s。对睡眠支承异步装卸 1 万轮零掉穿，TSan 无竞态。 | 4 工人，1,024 活跃、9,000 休眠、128 岛 ≤ 2,500 µs，纯睡眠 9,000 体 ≤ 100 µs |

CachyOS 原生复跑 Phase 1 至 Phase 3，沿用项目依赖与预设。

```bash
cmake --preset release
cmake --build --preset release --target omg_physics_tests omg_physics_bench omg_rigid_tests omg_rigid_bench omg_streaming_tests omg_streaming_bench omg_home_tests omg_planet_tests
ctest --preset release -N -R 'Physics|PhysicsRigid|PhysicsStreaming|Interior|PlanetTerrain'
ctest --preset release --no-tests=error --output-on-failure -R 'Physics|PhysicsRigid|PhysicsStreaming|Interior|PlanetTerrain'
./build/release/omg_physics_tests --gtest_output=xml:build/physics.xml
./build/release/omg_rigid_tests --gtest_output=xml:build/rigid.xml
./build/release/omg_streaming_tests --gtest_output=xml:build/streaming.xml
./build/release/omg_streaming_bench build/p3-final-samples.csv > build/p3-final-summary.csv
./build/release/omg_rigid_bench all all build/p3-rigid-samples.csv > build/p3-rigid-summary.csv
for i in 1 2 3; do ./build/release/omg_physics_bench > "build/physics-$i.csv"; done
```

### Phase 1 实测与限制

候选 `8fae294`，Windows x64、i7-6800K、MSVC 14.52、CMake/Ninja Release、/fp:precise。三目标清理重编，独立 CTest 27/27，10 个物理用例乱序 10 轮共 100/100。8 球竖直对齐，最后 3,000 步的峰值穿透 **0.030139 µm**，峰值速度 **0.000283 mm/s**，平移后最大高度差 **0.234936 µm**。这里只测稳态竖直球堆。初版 20% 偏置在同一窗口 2,562 步未保持全部热启动，最大穿透 2.66 mm。改为 1.5% 后满足上述门槛，代价是大重叠修正较慢，另测 10 mm 初始重叠在 120 步后残留 < 10 µm。

| 独立复测轮次 | p50 µs | p95 µs | 最大 µs |
|---|---:|---:|---:|
| 1 | 77.4 | 134.9 | 1,308.2 |
| 2 | 76.4 | 142.2 | 604.8 |
| 3 | 75.9 | 140.0 | 2,022.0 |

最后一步累计 8,320 次候选检查、256 次接触、256 次热启动。64 球受测 PMR 常驻 361,132 B，步内新增分配 0。另以 MSVC 调试 CRT 分配钩子覆盖同负载预热和采样，分配及重分配合计 0。单独以 MSVC AddressSanitizer 编译物理与 GoogleTest 源码，10/10 通过。尾延迟波动显著，不能将 p95 当作硬实时上限。尚未做 CachyOS/Clang、TSan、运行时呈现、真实异步流送或其他形状测试。没有与传统大步求解器做等精度性能比较。

### Phase 2 实测与限制（历史基线，P3 复测见下节）

候选 `221d9b9`，Windows x64、Intel Core i7-6800K、MSVC 14.52、CMake/Ninja Release、/O2 /fp:precise、单线程。以下数据来自 [omg_rigid_bench](../tools/rigid_bench.cpp)，每轮重新建世界。各列以第 1 / 2 / 3 轮顺序列出。单位均为每固定步的墙钟微秒，不含建场和 CSV 写出。计时覆盖力、树、窄相、约束、覆盖查询和事务提交。p50、p95 取排序后对应的最近秩。

**512 体吞吐**　32×16 支平放的动态胶囊与一块固定箱体地板接触。每轮预热 600 步、采样 3,000 步。所有档位都是 512 个候选对，末子步平均 1,024 个接触点、1,024 个实际带支撑热启动的点。没有休眠或跳过活跃体。每轮受测 PMR 常驻 1,327,560 B，预热和采样的新增 PMR 分配与进程 C++ new 计数均为 0。

| 频率与子步×迭代上限 | p50 µs | p95 µs | 最大 µs | 每轮 p95 ≤ 1,500 µs |
|---|---|---|---|---|
| 60 Hz 4×2 | 1691.2 / 1694.2 / 1689.8 | 1919.6 / 1916.1 / 1906.7 | 3473.2 / 3431.7 / 3197.8 | 超预算 |
| 60 Hz 8×1 | 3260.6 / 3254.0 / 3259.6 | 4003.2 / 3550.7 / 3708.6 | 6981.2 / 12928.1 / 6295.2 | 超预算 |
| **60 Hz 1×8** | **434.5 / 432.1 / 432.3** | **655.9 / 640.8 / 647.2** | 1528.1 / 1217.6 / 1179.5 | 通过 |
| 120 Hz 2×2 | 848.5 / 850.3 / 849.1 | 967.7 / 1219.6 / 1118.4 | 1749.6 / 2007.3 / 9072.6 | 通过 |

**堆叠精度**　同一组 10 层 1 m 均质立方箱，从对齐相切开始，自重为 9.81 m/s²。每轮模拟 60 s，取末 10 s，60 Hz 为 3,600 步取最后 600 步，120 Hz 为 7,200 步取最后 1,200 步。穿透取每步所有子步窄相最大负间距，抖动取各质心速度模峰值。三轮几何与速度峰值相同，水平质心漂移各档均为 0 mm。

| 档位 | 峰值穿透 mm | 峰值速度 mm/s | 末子步平均接触 / 热启动 | p50 µs | p95 µs |
|---|---:|---:|---:|---|---|
| 60 Hz 4×2 | 0.000954 | 0.095657 | 40 / 39.98 | 44.4 / 43.8 / 43.8 | 51.6 / 59.0 / 75.7 |
| 60 Hz 8×1 | 0.004113 | 1.325922 | 40 / 39.91 | 77.0 / 77.0 / 77.9 | 92.6 / 92.7 / 93.8 |
| **60 Hz 1×8** | **0** | **0.000035** | 40 / 40 | 16.4 / 16.4 / 16.5 | 16.8 / 17.3 / 18.3 |
| 120 Hz 2×2 | 0.001013 | 0.116108 | 40 / 39.92 | 22.1 / 22.1 / 22.3 | 22.8 / 22.7 / 22.8 |

**默认选择 60 Hz 1×8**。每个子步都要更新动态树并重新生成流形。当前稳态负载下，单子步配合双点法向求解和精确收敛退出，测得的抖动与耗时均最低。120 Hz 2×2 缩短物理插值的时间间距，但每秒固定步数翻倍，需按每秒总成本决定是否启用。单子步在高速或薄壁接触上更容易漏撞。两组稳态夹具没有覆盖密集互撞、非均匀质量链和长时间持续翻滚，数据不可外推为动态最坏帧承诺。

| 独立验收项 | 实测 |
|---|---|
| 宽相 | [固定种子 0x28ad19](../tests/physics_bvh.cpp)，10 万组各 16 代理，1,200 万参考对，249,507 个相交对，持续更新和逆序重建均零漏检、零多报 |
| 默认档精度 | 三维质心位移峰值 0.000472 mm。静摩擦 μs=0.6，起滑角 30.917969°，误差 0.045788°。动摩擦 μd=0.4，初速 1 m/s，零净加速度临界角 21.816406°，误差 0.014997°。用沿坡和法向重力分量二分测量 |
| 形状与滚动 | [几何测试](../tests/physics_geometry.cpp) 覆盖惯量、四形状两两正反向、裁剪、旋转箱与胶囊距离。胶囊及倾斜凸包下落翻滚 600 步，质心峰值速度 4.255703 m/s，末高度分别落在 0.25、0.30 m 的 ±0.01 m 内 |
| 局部精度 | 三轴平移 (10⁷, −10⁷, 10⁷) m，连续变换原点并绕 (1,2,3) 轴每次旋转 0.017 rad，共 1,000 步，接触点最大偏差 0.007684 mm |
| 状态完整性 | [事务测试](../tests/physics_rigid.cpp) 模拟 600 步缺块，已提交位移变化 0。10,000 次同 ID 销毁复用无过期句柄复活、无旧支撑热启动。分别缩紧候选、接触、行、事件预算，显式报告需求且未部分发布。对扩容的 8 处申请分别注入失败，旧状态与重试预算均保留 |
| 内存及回归 | 另以调试 CRT 的分配钩子计数，默认 512 体负载三轮各 0 次分配或重分配。独立 CTest 52/52，含原 27 项及新增 25 项。种子 4216 乱序重复 10 轮，两个物理测试程序共 350/350。MSVC AddressSanitizer 同编 GoogleTest 与物理源码，35/35 |

本机原始样本为 `build/p2-final-samples.csv`，汇总为 `build/p2-final-results.csv`，测试记录为 `build/p2-independent-*`、`build/p2-asan.log`、`build/p2-heap.log`。构建产物不入库。现有 Windows 构建目录的 Ninja 中文头文件前缀识别有误，物理目标在头文件变更后清理重编，室内旧测试沿用 P1 的构建目录临时 mkdtemp 适配。未实测 CachyOS/Clang、TSan、游戏内画面或真实异步区块。

### Phase 3 验收与 Phase 2 复测

代码候选 `315b14f`，Windows x64，Intel Core i7-6800K，MSVC 14.52，CMake + Ninja Release，物理库 /O2 /Ob3 /fp:precise。延迟是单线程墙钟时间，非实时保证。三轮各重建场景，每轮预热 600 步、采样 3,000 步。箱堆单独模拟 60 秒，统计末 10 秒。未使用渲染循环、限帧或休眠。以下三项一组的数据按运行顺序列出。

#### 前置修复及四档对照

[冻结与跨格回归](../tests/physics_rigid.cpp) 在缺块 600 步期间逐步检查 alpha 为 0、0.25、0.5 和 1 的位姿。跨越 128 m 的夹具每步 0 次重插，四个子步共 1 次完整窄相、3 次锚点更新。原先由单体跨线引发的原点跳变已移除。另有[斜四面体内嵌球体](../tests/physics_geometry.cpp)与[因冲量跨出覆盖范围的回滚](../tests/physics_streaming.cpp)。

| 档位 | 512 体 p50 µs | 512 体 p95 µs | 最慢步 µs | 十层箱堆 p50 / p95 µs 范围 | 穿透峰值 mm | 峰值速度 mm/s |
|---|---|---|---:|---|---:|---:|
| 60 Hz 4×2 | 895.8 / 895.3 / 888.8 | 1267.7 / 1185.4 / 1135.1 | 4216.9 | 21.9–24.1 / 23.6–25.8 | 0.000477 | 0.011695 |
| 60 Hz 8×1 | 1298.6 / 1288.9 / 1289.2 | 2234.0 / 1945.5 / 1917.0 | 4609.4 | 32.2–32.4 / 32.4–51.5 | 0.003695 | 0.794421 |
| 60 Hz 1×8 | 423.3 / 424.1 / 423.3 | 765.8 / 710.5 / 463.3 | 2774.7 | 14.8 / 15.0–15.1 | 0 | 0.000045 |
| 120 Hz 2×2 | 621.8 / 617.5 / 612.5 | 1681.1 / 1068.9 / 832.1 | 2268.1 | 14.7–15.2 / 14.9–43.3 | 0.000477 | 0.046495 |

各档水平漂移均为 0 mm。吞吐夹具保持每步末子步 1,024 接触、1,024 热启动，PMR 和进程 new 新增均为 0。4×2 的三轮 p95 从 `01a41ae` 基线的 1919.6 / 1916.1 / 1906.7 µs 降至 1267.7 / 1185.4 / 1135.1 µs。Part A 单独验收时三轮为 1091.0 / 1492.8 / 914.6 µs，同一中间版本四档连跑曾有一轮 1904.4 µs。改动同时涉及锚点复用、无冲突接触的循环合并、角雅可比缓存和 MSVC 内联策略，不能将差值全部归因于某一项。最终 4×2 三轮均通过，保留成本更低的 1×8 默认值。8×1 仍超预算，120 Hz 2×2 有一轮超出 1,500 µs。

#### 流送、碰撞与时延

[无头基准](../tools/streaming_bench.cpp) 使用 10⁷ m 锚点、8×8 个边长 16 m 的常规块、256 个无休眠动态球。240 个球承受重力并接地，16 个显式 CCD 球以 10.5 m/s 在平行墙之间错相往返，默认 60 Hz 1×8。每个采样步均检查 256 个静态接触点和 16 个 CCD 体，每轮实际处理 2,400 次 TOI。100 m/s 薄墙正确性使用下方独立夹具。

| 计时区间 | p50 µs | p95 µs | 最大 µs |
|---|---|---|---|
| 单次固定步 | 584.3 / 579.6 / 580.3 | 933.7 / 830.7 / 1067.0 | 2872.1 / 2641.4 / 3538.1 |
| 一批挂载 64 槽 | 2.6 / 2.5 / 2.6 | 2.6 / 2.5 / 2.6 | 11.2 / 10.0 / 6.3 |
| 一批卸载 64 槽 | 1.3 / 1.3 / 1.2 | 1.4 / 1.3 / 1.3 | 6.2 / 6.7 / 4.1 |

批提交只计物理线程 commit 的完整预检和发布，封页、资源回收与烘焙单独执行。中间候选一次挂载曾达 2159.8 µs，最终三轮挂卸均低于 100 µs。单步最大值仍有调度长尾。预热和采样期间物理 PMR 及全进程普通和对齐 C++ new 计数均为 0。另以 /MDd 的调试 CRT 用 `_CrtSetAllocHook` 记录分配和重分配，三轮的队列与步进均为 0。探针不统计 OS 或驱动在进程堆之外的内存。

| 验收 | 结果 |
|---|---|
| [真实地形与射线](../tests/physics_chunk.cpp) | TileStream 的实际缝合 Patch，提交前不可捕获。任务池后台烘焙后对照 100,000 条内部径向射线，0 漏检，距离误差峰值 1.968586 nm。另验 L18 与 L17 跨面 7 个共享边采样点和缺任一侧时的 Pending。 |
| [连续碰撞](../tests/physics_streaming.cpp) | 半径 1 cm、100 m/s，从两侧撞击相距 2 cm 的两面三角墙 10,000 次，0 漏撞，位置误差峰值 0.000127 mm。反弹走廊第 5 次事件需求触发整步回滚，分为两个 120 Hz 步重试，合计 6 次撞击且终点正确。另测动态对撞、反弹后候选、单向层及[旋转重新接近](../tests/physics_continuous.cpp)。 |
| 八层跨缝箱堆与楼层 | 常规跨格和跨立方体面均使用人工连续平面，两组 60 s 末 10 s 穿透峰值均为 0.000060 mm，底层始终四点。四层独立支承和上下空间射线通过。未在崎岖天然地形上复现该箱堆精度。 |
| [受控异步重放](../tests/physics_pages.cpp) | 负千万米锚点、两工人门控、跨面混合 LOD 和双层支承。10,000 轮乱序、排队取消、晚到、卸载和重挂，对照相同生效 tick 的同步版本。缺块位移变化为 0，每步两个独立支撑、重复接触 0，逐轮摘要一致，最终值 16819662335600311328。复用预烘焙块，不包含万次重新生成地形。另测 10,000 轮同槽修订号切换。 |
| 独立测试和审查 | CTest 78/78，含原 52 项、2 项前置新增和 24 项流送。三套物理程序种子 4216 乱序 10 轮共 610/610。MSVC AddressSanitizer 覆盖物理及其 61 项测试，61/61。行星和基础库链接现有 Release 二进制，未对它们重新插桩。独立审查通过。 |

本机数据在 `build/p3-final-{summary,samples}.csv`、`build/p3-rigid-{summary,samples}.csv`、`build/p3-independent-*`、`build/p3-asan.log` 与 `build/p3-heap.log`，不提交生成物。Windows 室内测试沿用前期 mkdtemp 构建适配。尚未实测 CachyOS、Clang、TSan 或交互游戏会话。静态场景需要调用方登记覆盖、提交租约并在步间回收，预烘焙建筑夹具不等于全城建筑已自动接线。P4 的睡眠、分岛、图着色及移动空间尚未实现。


## 5　最易出错的五处

1. **先转 float 再减原点** 会抹掉厘米级位移。先用 double 求差，最终只提交增量，平移与重定位都用同轨迹对照。
2. **把缺块判为未命中** 会让物体从边界落下。覆盖按扫掠体积、版本和支承判断，缺块冻结整个依赖岛，入射与反弹路径分开检查。
3. **热启动复用过期约束** 会把偏置或旧地面冲量注入新物体。使用几何版本、局部锚点和法线一致性，记录整段峰值及能量，不能只看末帧。
4. **后台完成顺序影响解算** 会把调度噪声写进存档。稳定 ID、固定步提交、确定性着色、按键合并事件，并记录覆盖的生效时间。
5. **在热路径隐含分配与释放** 会放大长尾。预留持久页、按工人重置暂存区，限制任务提交、延迟回收最后一个租约，PMR 与进程分配探针交叉核实。
