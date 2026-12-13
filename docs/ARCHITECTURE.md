# 架构与依赖

程序入口为 `game/runtime/main.cpp`。Core 的 Application 驱动窗口线程，game/runtime/runtime.cpp 实现各阶段回调，组织 SDL 事件、模拟时间、场景、可见性与 RHI 提交。代码采用 C++23，模块按照实际所有权分组。

| 组件 | 对外职责 | 实现依赖 |
|---|---|---|
| omg_foundation | 帧时钟、日志、资源槽、任务、场景和分块坐标 | C++ 标准库、Threads、GLM |
| omg_platform | 窗口、逻辑输入、事件、可执行文件资源路径 | SDL3、基础事件队列 |
| engine/renderer | 网格、材质、光源、帧描述、裁剪与渲染图 | GLM、标准库，参考场景另使用 Scene 和 ResourceManager |
| omg_rhi | 设备生命周期、呈现、回读、时间戳 | Vulkan 1.3、SDL Vulkan Surface、平台资源路径、帧描述 |
| omg_settlement | 地表测量、街区与建筑、室内平面、房间空气 | omg_environment_core |
| omg_home | 步行碰撞、操作、声音、存档和室内画面提取 | omg_settlement、omg_platform，可选 FreeType 与 Fontconfig |
| omg_runtime | 将输入映射为相机操作、渲染场景和诊断配置 | 上述组件 |

引擎上层只向 `Device::draw` 提交 `Frame`。命令缓冲、布局转换、交换链和 Vk 对象由后端持有。当前 RHI 的设备接口足以支持三角形、索引网格和三个场景通道。Buffer、Image、Shader 和管线构造位于后端；独立跨后端资源 API 要等第二种实际调用需求再扩展。

运行时显式选择 `Presentation::Window` 或 `Presentation::Offscreen`。两者共享帧图、命令提交、场景资源、时间戳及截图。无头模式下平台层用 SDL dummy 驱动持有进程内事件目标，跳过游戏手柄初始化。RHI 不创建显示表面，独立持有一张 sRGB 颜色附件。上次提交的 fence 完成后才复用它。改变尺寸或退出时设备先等待在途工作，随后销毁图像视图、图像和内存。没有可用的离屏设备或 dummy 驱动时返回错误，不会自动打开桌面窗口。

## 数据流

1. 平台与设备就绪后，后台加载器准备参考网格，主线程同时创建场景与相机。资源目录按任务完成状态发布只读 CPU 网格。
2. SDL 动作进入 FIFO 事件队列。按键状态驱动速度，鼠标拖动改变相机朝向。失去焦点清空按键状态。
3. 帧时钟将单调墙钟差分为固定模拟步。运动系统通过 ECS 更新双精度位置，每帧生成相机矩阵。
4. CPU 用裁剪空间六个平面分别在相机与光源视锥中保守测试各实例的局部包围盒。提交可见网格、相机与光源。图编译验证单写入者与读依赖并给出通道次序，后端录制、提交并呈现。
5. 关闭窗口后，先排空工作线程。随后设备等待在途工作结束并回收资源；SDL 窗口与平台上下文最后释放。

## 并发和边界

SDL 和 Vulkan 队列提交均在主线程。工作池的就绪任务在互斥锁外运行，通过不可变依赖、终态互斥锁和条件变量同步。资源表由所属线程修改；已发布网格以不可变共享引用留存至 GPU 缓存释放。内存统计覆盖显式 PMR 分配。每个实例可有多个材质子集。GPU 缓冲按网格身份共享，按上一提交围栏回收。详见 [渲染设计](RENDERING.md)。

地理、气候、城市、流送与持久化的边界见 [世界生成设计](WORLD_GENERATION.md)。实际代码先实现坐标和分块接口。游戏经济、物理、AI、音频等模块将在出现可验证的调用链时加入。

生命周期、调用顺序及部分构造失败处理见 [运行时](RUNTIME_LIFECYCLE.md)。系统与存储契约分别见 [ECS 与场景](ECS_DESIGN.md)、[资源](RESOURCE_MANAGEMENT.md)、[任务调度](TASK_SCHEDULER.md) 和 [内存](MEMORY_DESIGN.md)。

## 行星与流送

omg_planet 提供球面坐标、拓扑与选择、地形采样、碰撞、流送和检查点。生成任务只接收定义与块地址，返回同时包含 Mesh 和碰撞位置的不可变 Terrain。ResourceManager 负责请求句柄与取消，TileStream 负责预算及代次，Session 在窗口线程管理 Scene 相机、角色与 Frame。RHI 不持有行星地址，帧内通过共享网格租约维持资源。提交成功只意味着下一次绘制可以按队列顺序使用数据，释放仍受 GPU 完成围栏约束。见[世界生成](WORLD_GENERATION.md)。

## Phase 5 环境数据流

omg_environment_core 依赖 omg_planet，持有稳定的区域数组、群落、建筑和环境时钟。World.advance 按小时调用 weather、hydrology、ecology 与 indoorStep。omg_environment 为无窗口模拟与 CSV 入口，omg_environment_bench 独立测量任务和子系统。omg_runtime 的 EnvironmentView 持有已发布世界及最多一个后台副本。GPU 只读帧内的雾、太阳和角点字段，模拟不读回 GPU 状态。静态地形生成、物理接触与地形流送保持原有所有权。参见[模型、持久化与运行说明](ENVIRONMENT.md)。

## Phase 6 地表聚落

`omg_settlement` 依赖 `omg_environment_core`。选址从相同的行星定义实例化区域环境，并通过 `planet::sample` 读取原始细地貌与切蚀权重。施工网格独立于镜头、活动地形块和天气播放速度。逻辑顺序为选址与布局、道路图与公共路口、街区、临街地块、建筑、用户修改、容量与室内空间。任何步骤抛错均在候选对象上终止。

聚落生成器第 2 版将路口净空保存在 `Intersection::exclusion`，无需依赖渲染网格。`planNeighborhoods` 在分块筛选前决定街区形态、外侧用地和强度。外围地块有一条真实道路引用，其余边界仅约束用地。建筑在同一街区内按固定次序协商净空，保留入口、车位和重试序号。调试图、室内环境、市政和持久化读取同一快照。布局身份与旧版分离，详见[地块](PARCEL_GENERATION.md)和[建筑](BUILDING_SYSTEM.md)。

Runtime 在 `--settlement` 模式创建 SettlementView。其 Scene 相机、输入、ResourceManager、帧图、GPU 上传及回读均复用原运行时。Stream 在所有者线程发布不可变 Snapshot，Pages 对中大型场景按空间归属拆分几何。任务只捕获输入值或快照租约，窗口和资源目录不进入工作线程。Frame 的共享网格别名使快照或页存活至 GPU 使用结束。关闭时先清理 View 请求，再退出 Services。生成器、持久化和碰撞均可脱离窗口运行。详见[聚落设计与运行](SETTLEMENT.md)。

### 区域规划与局部生成的边界

1. [GlobalPlan](GLOBAL_SETTLEMENT.md) 冻结气候、九组分类与四层行政规划，在球面分配容量、用地和交通。常驻层只持有统计、空间身份及交通拓扑。
2. [RegionalStream](REGIONAL_STREAM.md) 在资源管理器中按格发布区域页。共享道路通过同一个接点 ID 缝合。把具体场址交给局部作业之前可为候选桥隧生成勘测剖面。
3. [局部生成](URBAN_MORPHOLOGY.md) 以 2 m 地表确定可建设性。用地先于地块确定，农田、道路、建筑和公共空间共享测区。业主增量最后叠加。[存档配方](REPLAY.md)和建筑修改日志用不同文件保存。

工程入口为 [CLI 与查看器](CIVILIZATION.md)。跨区服务目前通过规划图计算路径，连续导航几何只覆盖已测局部路段。临近细节由请求目标和局部相机决定。

## Phase 7 可进入建筑

[局部步行](INTERIORS.md)由 `SettlementView` 在有效测区发布后创建。场景持有快照，`Neighborhood` 引用同一份建筑、地块和地形网格。街边步道的[三角网格](../engine/settlement/approach.hpp)同时用于画面和 `GroundMap` 的高度查询。玩家世界位置用双精度保存。进入房屋无需换场景，碰撞查询转入以首层临街角为原点的建筑局部坐标。

- [Plan](../engine/settlement/interior.hpp) 从建筑外壳、地形和公用管网派生，以稳定 ID 标记楼板、房间、开口和楼梯连接。退台后的各层共用同一楼梯井。室内外共享入户门和门槛。
- [Neighborhood](../game/gameplay/neighborhood.cpp) 保存当前会话。手动控制与预设路线都交给 `step`。同一固定步中依次处理操作、门的旋转、人物移动和视高平滑。关门受阻时反向开门。已访问建筑的状态独立于显示网格。玩家靠近时才装配家具碰撞体。
- [State](../engine/settlement/home_state.cpp) 中的门窗、占用、开灯和空气按平面顺序排列。玩家所在房间承担人体负荷。每模拟秒及存档前结算积累的时长。门的等效交换量为 `0.10 × 净洞面积 × sin(|转角|)`，推拉窗按启闭计入一半玻璃面积，楼梯井保持相邻楼层连通。门外温湿度来自选址采样，太阳方位随存档时钟更新。
- [HomeScene](../game/runtime/home_scene.cpp) 提取可见楼层、门扇姿态、家具、灯与玻璃。门和锁的运动由会话推进。窗框的短时滑移动画属于显示缓存，重建时直接采用已保存的窗户状态。剖面检查不改变玩家位置。
- [StreetState](../game/runtime/home_mesh.hpp) 只保存远处能看见的入户门行程、房间灯和窗开关。任一值变化时，根据同一平面生成新的[临街网格](../game/runtime/home_street.cpp)。已提交帧可继续引用原网格。离开近景时清理室内网格和家具，保留已访问建筑的平面和会话状态。返回后再按需装配。
- 几何、碰撞和空气接口均不持有 Vulkan 对象。交互音频和离线录音消费同一组位置事件。无头验证不打开主机播放设备。存盘格式和发布次序见[步行存档](REPLAY.md#局部步行存档)。
