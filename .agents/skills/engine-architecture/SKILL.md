---
name: engine-architecture
description: "设计或评审 OMG 引擎的模块边界、公开接口、所有权、初始化与关闭顺序，适用于跨 Runtime、Scene、Platform、基础系统和 RHI 的变更。"
---

# 引擎架构

## 适用范围与约束

跨模块迁移、抽取公共接口、首次接入子系统时使用。局部函数修复交给对应专业技能。以 [架构与依赖](../../../docs/ARCHITECTURE.md) 和 [现有构建目标](../../../CMakeLists.txt) 为代码导航。保持自研 C++23 架构，SDL3 限于平台接合处，Vulkan 1.3 类型留在后端；用原生 CachyOS 的 Clang、CMake 与 Ninja 验证。

从 [命令行](../../../game/runtime/main.cpp) 追到 [运行循环](../../../game/runtime/runtime.cpp)。地表会话、环境和聚落各有入口。跨层需求需要检查 [CivilizationSession](../../../game/runtime/civilization_session.cpp)、[都市圈接入](../../../game/runtime/metro_world.cpp) 和独立 [查看器](../../../game/runtime/settlement_view.cpp) 是否消费相同身份、坐标和源数据。规划、流送与绘制各保留一个权威所有者。用命令行导出和运行时分别检验公共接口。

## 工作流程和实现指导

1. 从 Runtime 的调用处画出当前数据流。沿构建依赖与头文件追踪到实现，标明每个对象何时创建、发布、可变、取消和销毁。记录调用线程、数据所有者、错误传播、时间步和坐标单位。
2. 写出最小变更契约。列出现有调用者、稳定输入输出、失败后的可观察状态及兼容要求。优先把新接口接入一个可运行的垂直用例。譬如异步地形先让工作线程交付两个不可变块，然后由 Runtime 所属线程提交并验证相邻边，最后再扩展到缓存或流送。
3. 在模块边界转移窄数据。沿用 `FrameClock` 的固定模拟步，在模拟与呈现之间交付不可变快照。沿用 `ResourceStore` 的所有者线程与带代际句柄，以及 `Device::draw(Frame)` 的窄提交边界。跨系统持久 ID 需要独立的版本化定义。
4. 在声明公开接口前说明部分构造失败、旧请求晚到与关闭时的处理顺序。只有确实存在读取方或碰到第二种调用需求时，才扩大接口。针对当前语义保持单向依赖，配置组合从 Runtime 向下传递。
5. 更新 [架构文档](../../../docs/ARCHITECTURE.md) 的真实依赖、线程或生命周期。给关键取舍留下可核验的前提，明确后续仍待实现的功能。

## 质量检查和验收

- 公开接口能由现有调用方编译，或提供经测试的迁移。模块可以由单独的测试目标验证；最终从正常 Runtime 入口走通。
- 对初始化中途失败、关闭时在途任务和重复进入运行状态至少验证与变更有关的场景。失败路径的现有资源释放责任可从源码追溯。
- 常见错误包括跨层暴露 Vk 对象、按目录替代真实构建依赖、在持有锁时运行任意回调、把进程内句柄序列化，以及补进空模块来预留未来需求。

## 参考资料

- [OMG 基础系统的生命周期](../../../docs/ENGINE_DESIGN.md)。
- [Open Game Skills 的状态边界与重入验收](https://github.com/jammyfu/open-game-skills/blob/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/game-state-flow/SKILL.md)。借鉴状态边界、过期事件与重复结算的分析方法。
