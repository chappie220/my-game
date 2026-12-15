---
name: engine-architecture
description: 设计或评审 OMG 跨模块边界、公开接口、所有权与启停顺序。适用于 Runtime、Scene、Platform、基础系统与 RHI 的跨层变更；单模块局部修复请用对应专业技能。
---

# 引擎架构

## 适用与边界

- **触发条件**：跨模块迁移、抽取稳定公共接口、首次接入新子系统、理清初始化/关闭顺序与跨层数据所有权。
- **不适用**：单一模块内部算法、着色器或局部 Bug 修复，直接交由对应专业技能。
- **核心边界与入口**：以 [架构与依赖](../../../docs/ARCHITECTURE.md) 与 [构建目标](../../../CMakeLists.txt) 为准；SDL3 限于平台接合处，Vulkan 1.3 类型留在后端。沿 [命令行](../../../game/runtime/main.cpp) 追到 [运行循环](../../../game/runtime/runtime.cpp)，跨层场景核对 [CivilizationSession](../../../game/runtime/civilization_session.cpp)、[都市圈接入](../../../game/runtime/metro_world.cpp) 与 [聚落查看器](../../../game/runtime/settlement_view.cpp) 是否消费同一身份、坐标和源数据。

## 执行流程

1. **绘制当前数据与所有权流**：从 Runtime 调用点沿头文件和 CMake 目标追到实现，标明每个对象的创建/发布/可变/取消/销毁时机、所属线程、错误传播、时间步与坐标单位。
2. **定义最小垂直契约**：明确现有调用方、稳定输入输出、失败后可观察状态与兼容约束；优先用一个可运行的垂直用例验证新接口，再扩展到缓存或流送。
3. **保持窄边界与单向依赖**：遵循 `FrameClock` 固定模拟步，在模拟与呈现间传递不可变快照；沿用 `ResourceStore` 所有者线程与代际句柄、`Device::draw(Frame)` 窄提交边界。规划、流送与绘制各保留唯一权威所有者；配置从 Runtime 向下传递，跨系统持久 ID 使用独立版本化定义。
4. **先定失败与关闭语义**：声明公开接口前写明部分构造失败、旧请求晚到与关闭排空顺序；仅当出现第二个真实调用需求时才扩展接口，严格遵守 [边界校验与内部不变量](../../../AGENTS.md)。
5. **同步架构文档**：在 [架构文档](../../../docs/ARCHITECTURE.md) 记录真实依赖、线程与生命周期变更，并显式标出尚未实现的后续能力。

## 质量检查与验收

- 现有调用方无需未测破坏即可编译，模块可单独测试且能从正常 `omg_runtime` / CLI 入口贯通。
- 至少验证与改动相关的部分初始化失败、关闭时在途任务排空及重复进入运行状态，且资源释放责任可从源码直接追溯。
- 运行受影响的 CTest 套件与命令行导出/运行时双入口对比验证。

## 常见错误

- 跨 RHI 边界向引擎上层暴露 Vulkan 原生类型，或用目录结构冒充真实 CMake 依赖。
- 在持有互斥锁期间调用外部回调，导致死锁或重入破坏不变量。
- 将进程内句柄直接持久化，或提前创建空模块、空抽象层预留未确认需求。

## 参考资料

- [OMG 基础系统的生命周期](../../../docs/ENGINE_DESIGN.md)
- [Open Game Skills 的状态边界与重入验收](https://github.com/jammyfu/open-game-skills/blob/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/game-state-flow/SKILL.md)
