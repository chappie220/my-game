# OMG 大世界刚体架构

**决策**　先建立可跑的数值对照组，保留同一组夹具逐步替换宽相、接触几何和调度器。优先守住两个约束：未就绪的地表不能被当成空地，渲染原点迁移不能改变物理轨迹。物理采用米、千克、秒、弧度和右手系。

**当前交付**　`omg_physics` 同时提供 [P1 球体对照组](../engine/physics/sphere_island.hpp) 和 [P2 通用刚体世界](../engine/physics/rigid_world.hpp)。前者保持 60 Hz 4×2，后者默认 60 Hz 1×8。两者都由独立测试和无头基准驱动，现有室内玩家控制器与实际流送保持原行为。下面的完整数据流包含 P3–P4 后续设计。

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

## 3　Phase 2 已实现的接口与约束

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
- 世界状态使用 double 中心及世界朝向。每步由最小 ID 体与 LocalFrame 原点选定 256 m 网格锚点，双精度减去锚点再转 float，局部中心任一分量超出 ±256 m 显式报错。当前每个 World 是单个有界组。位置增量、速度、角速度、转动矩阵和逆惯量分列连续，碰撞和约束只在局部 float 中执行。提交时位置仅加 `axes * dvec3(dx)`。换轴先将旧二维冲量展开成向量，和法线一起转入新基底并重投影，锚点仍在物体局部空间。Gravity 区分匀强和向心场，场配置只在构造时验证，行星中心无方向显式失败。
- [DynamicTree](../engine/physics/dynamic_tree.cpp) 使用 2N−1 个平坦节点，目前同树容纳静态、动态、运动学代理。紧界含接触带，胖界另加裕量及 `(|v| + |ω|r) × fixedDelta`。紧界未越出胖界只更新紧界。叶对二次比较紧界，遍历按最低公共祖先唯一产出，再按稳定 ID 对排序。最坏候选仍为平方级。双方掩码同时许可才进入窄相。单向碎片从核心接收速度影响，核心一侧响应为零，碎片无法向两个核心传递冲量。P2 尚不建岛。
- [窄相](../engine/physics/rigid_collision.cpp) 对球与胶囊使用线段最近点，对多面体使用面轴、边叉积 SAT 和参考面裁剪，同向箱有解析路径。单一凸接触多边形按对角线两侧最远点选最大面积四边形。复合体多子件的离散接触集合以保留最深点和增大覆盖面积为准，增量压缩到每体对四点，不保证枚举全部子件组合后的全局最优。重合圆形核心无唯一法线时显式失败。

### 约束、存储和提交

1. [World::step](../engine/physics/rigid_world.cpp) 每子步积分外力、更新动态树、生成接触并准备速度行。子步重算几何，按有序 ID、子件、特征、局部锚点与法线匹配旧流形。仅持续支撑沿用冲量并按新旧 h 比缩放。法向入射速度超过 0.5 m/s 时单独计算恢复目标，与穿透修正取较大值，不叠加能量。撞击行的支撑与切向缓存写零。
2. [速度求解器](../engine/physics/rigid_solver.cpp) 将相对的支撑点组成双行互补问题，近奇异或单点采用标量投影。硬接触每子步采用 0.8% 穿透偏置。可通过 `configure(schedule, Spring{k,c})` 启用柔性法向行，γ=1/[h(c+hk)]、β=hk/(c+hk)，分母增加 γ、残差减去 γλ，法向累计冲量非负。切向按整个支承面在中心求解二维有效质量，抗扭冲量除以接触半径后与平动共用静锥预算，超限投影到动锥。切向缓存按支撑力分摊回各点。迭代数是上限，只有整轮所有冲量精确不变才提前退出。
3. 候选对、接触点、行、事件各有独立的预分配 PMR 连续页，以活动计数 O(1) 复位。Budget.rows 每点预留三标量的预算，切向在面内合并。跨帧流形加两张候选页，事件采用提交页和写页。触发器按子步、ID 对记录每次重叠，不施加冲量。容量不足返回 insufficientCapacity 与到达首个失败阶段的精确需求，步间 reserve 后整步重试。构造新页全部成功后才替换旧页。
4. 每子步检查实际起止点和包围半径。waitingForCoverage 或容量失败都保留之前完整的前后快照、速度、已提交缓存与事件。冻结期间读取当前姿态或用 alpha=1，冻结时间不补算。树只是加速索引，重试时由已提交状态刷新全部紧界。该查询只检查覆盖，P2 未实现通用 TOI、静态分块挂载和真实异步卸载。离散求解仍可能穿过高速薄障碍。

### 静态区块、提交和查询（P3 设计草案）

```cpp
struct ChunkKey {
    uint64_t world, object;
    uint32_t face, level, x, y, stitch;
    auto operator<=>(const ChunkKey&) const = default;
};
struct CookedChunk {
    ChunkKey key;
    uint64_t geometryRevision;
    LocalFrame frame;
    std::vector<Node4> nodes;      // owned, immutable after cooking
    std::vector<Triangle> leaves; // local metres + stable feature IDs
};
struct Slot { uint32_t index; uint64_t generation; };
struct Mount { Slot slot; std::shared_ptr<const CookedChunk> chunk; };
struct Unmount { Slot slot; ChunkKey key; };
using Command = std::variant<Mount, Unmount>;
struct Batch { uint64_t epoch, applyTick; std::span<const Command> commands; };
enum class Publish { accepted, busy, superseded };
struct Hit { BodyId object; uint64_t feature; double distance; glm::dvec3 point, normal; };
struct Miss {};
struct Pending { ChunkKey required; };
using RayResult = std::variant<Hit, Miss, Pending>;

Publish seal(PagePair& pages, Batch batch); // resource owner, copy into reserved write page
void commit(StaticTable& table, PagePair& pages, uint64_t tick); // simulation barrier
RayResult cast(const StaticView& view, const WorldRay& ray);
```

1. **生产**　后台读取不可变几何，按局部原点构建四路 BVH，输出平坦节点、叶子和校验信息。Node4 按轴存四个子界限，离线量化必须向外取整。大瓦片先细分至局部误差预算内。建筑多层面、地形 LOD 缝合、跨立方体面共享边在生产时验收。失败的网格上报生产错误，不能发布成空树。
2. **封页**　后台只交付完成品，资源所有者按期望 epoch、代次和当前 active 覆盖筛选，按 ChunkKey 排序。同一覆盖变更的增删必须成组，禁止半套 LOD 可见。两个预分配命令页用 free → writing → sealed → reading → free 状态移交，单生产者 release 封页，消费者 acquire 取页。busy 保留批次等待，旧世代返回 superseded。命令页拥有租约，不能保存来自临时数组的 span。
3. **挂载**　固定步间隙，确认旧查询读者退出、批次完整、槽代次和退休页容量满足，才替换槽并一次发布新 epoch。直接索引槽的摘除是 O(1)，K 条命令为 O(K)。查找键、唤醒受影响岛和销毁整棵树另计。旧租约移入有界退休队列，由资源线程跨屏障回收，步进不构树也不释放大块内存。页容量不足在提交前显式拒绝，不能忽略卸载或丢弃接触。
4. **覆盖**　按扫掠起终包围盒并集加旋转外扩、接触带和舍入裕量，用 double 枚举所有相交单元。普通分块沿用 [splitPosition](../engine/world/coordinates.hpp)，球面通过 Tile 邻接和 active 父子覆盖处理跨面与混合 LOD。精确接缝双边闭合测试，再按几何所有者和共享特征去重。不能把两个真实楼层去重成一层。射线按区间进入距离遍历，最近命中前还有未就绪区间就返回 Pending，整段已知且无命中才是 Miss。非法射线在入口失败。
5. **冻结**　步前用保守预测请求覆盖，保证当前位置及支承面已就绪。未就绪则延迟激活或冻结整个相连岛，保留速度并停止重力累加。冲量可扩大扫掠范围，提交前再检查实际轨迹。越出预取范围则撤销候选申请补块，不能截短位移。卸载先标记所有依赖岛，包括睡眠岛。重挂后按几何版本失效缓存、重建接触并唤醒。升降平台或地形编辑造成初始重叠时单独求解并报告超限，禁止直接改高度。
6. **可重复性**　相同初态、输入、有效覆盖和激活 tick 下，工作完成先后不得改变顺序。若网络或磁盘到达时间改变了可用 tick，实时模拟的冻结时长也会不同。需要严格重放时记录生效 tick、版本和冻结事件，或在约定 tick 等待全批就绪。稳定排序不能消除不同输入时间线的差异。

### 多岛调度与扩展（P3–P4）

```cpp
// P3–P4 algorithm sketch. All page sizes are fixed before dispatch.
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

- **多岛与关节**　P3 将当前同树的静态几何迁出。P4 在单组解算验证后按稳定键建岛，跨岛的新对必须合并并重算受影响的候选。长链超出单帧精度时需要更细的锚点，不能切断约束。车辆悬挂先用标量行，缩减坐标树按稳定根与关节拓扑独占自由度，只向接触行提供有效质量和冲量响应。
- **移动空间**　行星适配器复用 [PlanetFrame / Tangent](../engine/planet/coordinates.hpp)。载具内部的 LocalGrid 保存局部帧、线速度、角速度、线加速度和角加速度。进入时减车体线速度和 ω×r，再转轴。加速度减原点加速度、2ω×v、ω×(ω×r) 和角加速度叉乘 r。退出做逆变换，跨门槛保持世界速度连续。
- **选择性 CCD**　默认离散。若相对线位移加旋转弧长超过最小厚度一半，或标记高速体，查询 swept AABB 和最早 TOI。先解初始重叠，命中按时间、体对和特征排序，推进到命中并处理剩余时长。约定最多 4 次事件，耗尽返回显式预算状态并撤销该岛，交由细分重试，不把漏算的尾段当作成功。
- **岛与并行**　以动态双向约束并查集建岛，静态地面不能把整座城连成一岛。根取最小 ID，约束按稳定键排序。睡眠候选要求全岛连续 0.5 s 满足 |v| < 0.01 m/s、|ω| < 0.02 rad/s 且支承稳定。睡眠只保留代理和依赖索引。触碰、外力、运动学支承变化、重力或几何版本变化唤醒。P4 使用预分配工作索引、无共享写集和分批屏障，无锁性需在目标平台验证原子类型。大岛按固定顺序贪心着色，同色不共享可写体，颜色之间屏障。四路或八路约束按同色打包法线分量、有效质量、冲量和索引，标量尾部保持顺序，指令集按能力探测。
- **内存**　P4 持久页保存形状、代理、睡眠和跨帧流形。每工人预留对齐线性区，按计数前缀和划出候选对、岛索引、约束行和事件，平凡元素按游标 O(1) 复位。预检失败发布容量需求、保持上个快照，由所有者步外扩容重试。禁止隐式上游堆分配、截断对数或在同一步内部分提交后才报告不足。
- **活动泡**　复用 [Fidelity 和 Schedule](../engine/world/fidelity.hpp) 的单所有者原则。初始实验半径 128 m 内完整模拟、128–512 m 运动学或降频、之外退还世界层，20 m 滞回，按速度扩大预取距离。玩家、在途碰撞和整条受约束链提升到最高所需层级。脱水保存稳定 ID、权威位姿、速度、形状版本和 tick，恢复先对齐世界时间并等待覆盖，绝不双写或补算冻结期自由落体。

## 4　分阶段验收

每阶段保留前一阶段夹具。下列预算是首轮工程目标，固定 Release、同一 CPU、同编译选项、无渲染、预热 600 步再取 3,000 步，独立运行三轮，按每轮 p95 验收，另记 p50、最大值、候选数、接触数、堆分配数。时间指单个固定步的墙钟微秒，120 Hz 档每步模拟 1/120 s，单列的提交或查询另计。P3–P4 是计划，给出的 CTest 名为届时需要提供的独立入口。

| 阶段与独立夹具 | 正确性与稳定性门槛 | 平移、流送与调度门槛 | p95 预算 |
|---|---|---|---|
| **P1** `Physics.*` 球、平面、重力、插值 | 60 步自由落体符合半隐式离散解，误差 ≤ 20 µm。8 层等质量球堆 3,600 步，最后 3,000 步峰值穿透 < 0.5 mm、速度 < 2 mm/s，每步 32 次持续接触。12 m/s 正撞无提前悬停。 | 平移 10⁷ m 且逆序创建后高度差 < 10 µm。邻块回调缺失 600 步无漂移，恢复只推进一次。入射和出射分别缺块均回滚。 | 64 球、8 堆、单线程 ≤ 200 µs，步内分配 0 |
| **P2** `PhysicsRigid.*` 箱、胶囊、凸体、动态树、持久流形 | 10 万组固定种子代理对照全配对，漏检 0。10 层 1 m 箱堆 60 s，末 10 s 穿透 < 1 mm、质心漂移 < 2 mm。斜面静滑临界角误差 < 1°。 | 10⁷ m 下平移与换局部帧 1,000 次，接触点偏差 < 0.1 mm。模拟卸载时整岛位移 0，删除并复用槽位 1 万次无幽灵冲量。 | 单线程 512 活动物体、约 1,024 接触点 ≤ 1,500 µs，容量溢出无部分提交 |
| **P3** `PhysicsStreaming.*` 真实瓦片、建筑、流送与选择性 CCD | 缝合三角面 10 万射线与现有 raycast 对照，命中距离误差 < 0.5 mm。100 m/s、半径 1 cm 穿过 2 cm 厚墙的 1 万次试验漏撞 0。跨缝 8 层箱堆稳态穿透 < 1 mm。 | 10⁷ m 锚点，跨面、跨 LOD、负坐标和楼层。受控任务乱序、取消、晚到与重挂 10,000 轮，未就绪时下落 0，重复接触 0。相同生效 tick 的事件摘要一致。 | 单线程 256 体、64 块、16 个 CCD 体 ≤ 1,800 µs，另测 64 条挂卸提交 ≤ 100 µs |
| **P4** `PhysicsIslands.*` 休眠、并行、活动泡、移动空间 | 1/2/4 工人同构建 1 万步状态和事件逐步一致。20 层箱堆、单大岛彩色批次稳态穿透 < 2 mm，静止 2 s 后 ≥ 95% 休眠，支承变更一固定步内唤醒或冻结。 | 在 10⁷ m 坐标经历 1,000 次活动泡、移动空间进出，静止相对误差 < 1 mm，速度跳变 < 1 mm/s。对睡眠支承异步装卸 1 万轮零掉穿，TSan 无竞态。 | 4 工人，1,024 活跃、9,000 休眠、128 岛 ≤ 2,500 µs，纯睡眠 9,000 体 ≤ 100 µs |

CachyOS 原生复跑 Phase 1 与 Phase 2，沿用项目依赖与预设。

```bash
cmake --preset release
cmake --build --preset release --target omg_physics_tests omg_physics_bench omg_rigid_tests omg_rigid_bench omg_home_tests omg_planet_tests
ctest --preset release -N -R 'Physics|PhysicsRigid|Interior|PlanetTerrain'
ctest --preset release --no-tests=error --output-on-failure -R 'Physics|PhysicsRigid|Interior|PlanetTerrain'
./build/release/omg_physics_tests --gtest_output=xml:build/physics.xml
./build/release/omg_rigid_tests --gtest_output=xml:build/rigid.xml
./build/release/omg_rigid_bench all all build/p2-final-samples.csv > build/p2-final-results.csv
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

### Phase 2 实测与限制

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

## 5　最易出错的五处

1. **先转 float 再减原点** 会抹掉厘米级位移。先用 double 求差，最终只提交增量，平移与重定位都用同轨迹对照。
2. **把缺块判为未命中** 会让物体从边界落下。覆盖按扫掠体积、版本和支承判断，缺块冻结整个依赖岛，入射与反弹路径分开检查。
3. **热启动复用过期约束** 会把偏置或旧地面冲量注入新物体。使用几何版本、局部锚点和法线一致性，记录整段峰值及能量，不能只看末帧。
4. **后台完成顺序影响解算** 会把调度噪声写进存档。稳定 ID、固定步提交、确定性着色、按键合并事件，并记录覆盖的生效时间。
5. **在热路径隐含分配与释放** 会放大长尾。预留持久页、按工人重置暂存区，限制任务提交、延迟回收最后一个租约，PMR 与进程分配探针交叉核实。
