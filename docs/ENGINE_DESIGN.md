# 核心运行时设计

`Application` 驱动窗口所属线程。真实循环和故障注入测试共用一套 initialize、startup、poll、update、render、shutdown 契约。Runtime 是场景、资源目录、任务池、诊断用内存资源和 GPU 设备的组合入口。固定模拟时间、暂停和限帧语义见 [生命周期设计](RUNTIME_LIFECYCLE.md)。

## 事件与输入

每个所有者可持有独立的 `EventDispatcher<T>`。订阅键标识本通道内的逻辑接收者。订阅令牌只可移动，离开作用域或 reset 后停止投递。处理器捕获的依赖必须覆盖令牌的寿命。队列拥有事件值，派发时获取 FIFO 批次和弱监听者快照。回调内发布和订阅在后续批次生效，退订立即生效。递归调用 dispatch 返回。回调异常中止本批，已发布到下一批的事件保留。订阅、销毁令牌和派发均在所有者线程。离散事件派发成本随本批事件数与监听者数的乘积增长。

Application 发布 initialized、started、stopping，并通知暂停、挂起或恢复转换。SceneManager 发布活动场景的新旧句柄，ResourceManager 在所有者轮询时发布带资源 ID 和代际句柄的加载结果及卸载通知。场景、资源和窗口使用各自的通道。SDL 适配层将键鼠、滚轮、手柄按钮和轴转换为 OMG 的输入值。高频指针和轴事件直接更新输入状态，每个物理事件 O(1)，避免逐次向所有监听者广播。

`Window::poll` 开始新输入帧，清除边沿及增量，保留按住状态和绝对位置。按下与释放发生在同一帧时可同时查询两个边沿。失焦会释放按键并清除轴值和拖动；手柄移除会清除它的状态，可选择仍连接的设备。当前每个窗口持有一个活动手柄。通过 `Window::mapping().bind(action, bindings)` 更换动作与键、鼠标按钮、手柄按钮/轴之间的映射。默认 WASD 与左摇杆决定速度，左键拖动改变相机朝向，Tab 切换参考绘制路径。

## 可复用模块

- [任务调度](TASK_SCHEDULER.md) 定义 DAG、异常、取消及退出排空。
- [资源管理](RESOURCE_MANAGEMENT.md) 定义引用、异步发布与 GPU 寿命边界。
- [内存设计](MEMORY_DESIGN.md) 记录 PMR 对齐、诊断和分配器选择。
- [实体、场景与相机](ECS_DESIGN.md) 定义组件登记、系统查询、层级缓存和坐标变换。

## 验证入口

`ctest --preset debug -R '^foundation$'` 执行基础系统、生命周期、事件、场景与并发用例。可用 `build/debug/omg_foundation_tests --gtest_list_tests` 查看实际用例。以 `-DOMG_GRAPHICS_TESTS=ON` 配置[无头回归](RENDERING.md#自动化图形测试)，覆盖 SDL 事件、模拟焦点、虚拟手柄、真实 Vulkan 提交、两种相机投影和离屏图像回读。ASan/UBSan 和 TSan 分别用独立预设运行 CPU 回归。
