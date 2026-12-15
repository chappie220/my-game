---
name: cpp23-engineering
description: 实现或审查 OMG 的 C++23 基础系统代码，覆盖 RAII、值语义、代际句柄、std::pmr、任务依赖、异常安全与并发关闭。Vulkan 同步请用 vulkan-rhi。
---

# C++23 系统工程

## 适用与边界

- **触发条件**：基础容器、资源槽与代际句柄、异步任务调度、内存分配器、跨线程生命周期及局部数据布局。
- **不适用**：Vulkan 命令/屏障同步交 `vulkan-rhi`，跨引擎模块依赖拆分交 `engine-architecture`。
- **代码规范基线**：遵守 [AGENTS.md §5.1–§5.2](../../../AGENTS.md)，仅在真实信任边界校验并显式失败，内部直接用 `assert` 或类型化状态执行不变量，禁止静默兜底与无效守卫；引入新 C++23 库特性时必须在基线 Clang/Ninja 工具链实编调用点。

## 执行流程

1. **明确所有权与异常安全**：从现有调用方列出拥有、借用与共享关系及借用期限。可移动 RAII 类型须保证移出态可安全析构、异常中断时释放已获资源；仅在跨生命周期共享时引入共享所有权。
2. **复用代际存储语义**：对照 [ResourceStore](../../../engine/resources/resource_store.hpp) 与 [ECS Registry](../../../engine/ecs/registry.hpp)。`Handle` 由所有者域、槽位与代际定位，失效读取返回空（`std::optional`/空指针）；随机读取/回收 `O(1)`，槽遍历 `O(S)`，须防代际回绕复活旧句柄。
3. **遵循任务调度与无死锁约束**：对照 [TaskSystem](../../../engine/threading/task_system.cpp)、[区域队列](../../../engine/settlement/generation_queue.cpp) 与 [调度回归](../../../tests/tests_systems.cpp)。`submitAfter` 接同域依赖，`cancel` 仅对排队任务生效；非工作线程用 `Task::get`，嵌套调用按 `TaskSystem::onWorker()` 走内联或异步续接，禁止工作线程阻塞等待同池任务；并行循环抛错时须保证捕获引用活到最后读者退出。
4. **实测分配与局部布局**：先用 [CountingResource](../../../engine/memory/counting_resource.hpp) 实测分配次数、峰值和批量成本。保证寿命顺序 `上游内存资源 > 适配器 > 容器`；阶段缓冲适用线性分配，跨帧所有权与超预算策略须显式声明。仅在队列采样证实瓶颈后再更换工作池数据结构。
5. **原子发布与确定性声明**：在拥有者完成构造与校验后一次性发布新值；分配失败、构造异常与关停后提交不得污染已发布状态并须保留原始错误。浮点可重复性须注明编译器、CPU 特征与容差。

## 质量检查与验收

- 运行基线构建与测试，以及受影响的 Sanitizer 预设并分别记录结果：
  ```bash
  cmake --preset debug && cmake --build --preset debug && ctest --preset debug --no-tests=error --output-on-failure
  cmake --preset asan && cmake --build --preset asan && ctest --preset asan --no-tests=error --output-on-failure
  cmake --preset tsan && cmake --build --preset tsan && ctest --preset tsan --no-tests=error --output-on-failure
  ```
- 覆盖跨所有者/过期句柄、前置任务失败、线程池关闭排空；涉及容量或共享所有权时补充分配失败、部分构造和并发竞争用例。

## 常见错误

- 在内部热路径重复校验已信任状态，或对违反内部不变量的输入返回静默默认值掩盖 Bug。
- 跨结构修改保存可失效迭代器或 `std::span`，或在持锁状态下执行外部回调。
- 异步任务按引用捕获局部变量，或假定特定 CPU 指令集恒可用。
- 将 `std::pmr` 局部适配器计数误作整进程内存占用。

## 参考资料

- [OMG 基础系统文档](../../../docs/ENGINE_DESIGN.md)
- [C++ Core Guidelines 资源管理章节](https://github.com/isocpp/CppCoreGuidelines/blob/5baf9fe252d034e8363217efc6e12c2215f2a442/CppCoreGuidelines.md#s-resource)
