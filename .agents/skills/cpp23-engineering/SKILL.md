---
name: cpp23-engineering
description: "实现或审查 OMG 的 C++23 系统代码，覆盖 RAII、值语义、代际句柄、std::pmr、任务依赖、异常安全与局部数据布局。"
---

# C++23 系统工程

## 适用范围与约束

用于基础容器、异步计算、分配器和跨线程生命周期。Vulkan 命令与 GPU 内存同步交给 Vulkan RHI 技能，构建依赖变更遵守 OMG 依赖评估。使用 CachyOS 的 Clang、CMake 预设和 Ninja；采纳新的 C++23 库特性时在基线工具链编译真实调用点。

## 工作流程和实现指导

1. 从现有调用方列出拥有、借用和共享三类关系及借用期限。可移动 RAII 类型应保证移出状态可析构，异常中断时释放已获得的资源。仅当两个对象确实共同跨过生命周期边界时才引入共享所有权。
2. 对存储先检查 [ResourceStore](../../../engine/resources/resource_store.hpp) 与 [ECS Registry](../../../engine/ecs/registry.hpp)。`Handle` 的所有者域、槽和代际共同定位对象；失效读取返回空。资源槽随机读取、回收为 O(1)，槽遍历按已分配槽数 O(S)，空间 O(S)。借用引用会在槽删除时失效。防止代际回绕时复活旧句柄。
3. 对并发先检查 [TaskSystem](../../../engine/threading/task_system.cpp)。`submitAfter` 可接单项或一组同域依赖。任务已有高、中、低优先级，`cancel` 只对排队任务生效。非工作线程通过 `Task::get` 观察结果。嵌套调用按 `TaskSystem::onWorker()` 走内联路径或异步续接，避免工作线程等待。并行循环中途抛错也要保证任务捕获的引用活到最后一个读者退出。参考 [区域队列](../../../engine/settlement/generation_queue.cpp) 和 [调度回归](../../../tests/tests_systems.cpp)。
4. 对实时分配先通过 [CountingResource](../../../engine/memory/counting_resource.hpp) 与现有微基准测分配次数、峰值和批量成本。上游内存资源需比适配器活得更久，适配器比容器活得更久。按阶段释放的缓冲适合线性分配，跨帧所有权和超预算处理必须另外说明。工作池扫描就绪项最坏随队列长度线性增长；只有队列采样显示瓶颈后才比较依赖计数或分工作者队列。
5. 在拥有方完成校验，再一次性发布新值。分配失败、构造异常及关停后提交保持已发布状态一致，日志保留原始错误。跨平台与浮点可重复性的承诺要写清编译器、CPU 特征和可接受误差。

## 质量检查和验收

- `cmake --preset debug`、`cmake --build --preset debug`、`ctest --preset debug` 覆盖常规入口。运行受影响的 `asan` 和 `tsan` 预设，分别记录编译和测试结果。
- 测试跨所有者和过期句柄、前置任务失败、池关闭排空。新增涉及容量或共享所有权的路径时覆盖分配失败、部分构造与竞争。
- 常见错误包括保存可失效的迭代器或 `span`、用户回调持锁执行、捕获局部引用后跨线程、假定某 CPU 指令始终可用，以及把 PMR 适配器的局部统计解释为整进程内存。

## 参考资料

- [OMG 基础系统文档](../../../docs/ENGINE_DESIGN.md)。
- [C++ Core Guidelines 的资源管理章节](https://github.com/isocpp/CppCoreGuidelines/blob/5baf9fe252d034e8363217efc6e12c2215f2a442/CppCoreGuidelines.md#s-resource)。外部阅读资料，采用 OMG 自己的说明和示例。
