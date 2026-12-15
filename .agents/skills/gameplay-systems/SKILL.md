---
name: gameplay-systems
description: 实现和验证 OMG 的玩家控制、镜头切换、角色定制界面、门窗交互、会话状态与香洲可玩循环。适用于暂停恢复、失效交互、异步切场和防重复结算。
---

# 玩法状态与交互

## 适用与边界

- **触发条件**：玩家输入与镜头控制、香洲角色捏脸/交互会话、局部街区步行与门窗操作、暂停/失焦状态迁移及防重复业务结算。
- **不适用**：持久化文件协议交 `save-persistence`，物理碰撞扫掠交 `physics-simulation`，NPC 自主规划交 `autonomous-npc`。
- **真实入口**：
  - 主循环与镜头：[参数入口](../../../game/runtime/main.cpp)、[RuntimeConfig](../../../game/runtime/runtime.hpp)、[运行循环](../../../game/runtime/runtime.cpp)、[planet::Session](../../../game/runtime/planet_session.cpp)、[Expedition](../../../engine/persistence/planet_state.hpp)、[SettlementView](../../../game/runtime/settlement_view.cpp) 与 [metro::View](../../../game/runtime/metro_view.cpp)。
  - 香洲可玩模式与角色定制：[角色定制器](../../../game/character/creator.hpp)（24 项外观参数、4 分类与 3 镜头预设）、[角色模型](../../../game/character/model.hpp) 与 [香洲可玩说明](../../../docs/XIANGZHOU_PLAYABLE.md)（就业规划容量不等于已实现的职业/工资/背包结算）。
  - `--play` 局部街区步行：[步行会话](../../../game/gameplay/neighborhood.cpp)、[HomeView](../../../game/runtime/home_view.cpp)、[HomeTour](../../../game/gameplay/home_tour.cpp) 与 [门窗交互](../../../game/gameplay/door_controls.cpp)。

## 执行流程

1. **绘制完整状态转移表**：沿 `main.cpp`、[窗口实现](../../../engine/platform/window.cpp) 与 [帧时钟](../../../engine/core/frame_clock.hpp) 追踪输入到 tick 的链路，显式定义源状态、事件、前置条件、目标状态与副作用，明确暂停、失焦和卸载时输入锁存、音频与模拟的行为。
2. **隔离输入意图与权威提交**：用 C++23 值对象表示玩家意图，在世界 tick 起点按稳定顺序消费（单 tick 消费 `m` 条命令为 `O(m)`）。查询与实际提交间重新校验实体代际、距离、朝向、所在房间、供电与锁舌状态，条件失效时给出明确拒绝反馈且不卡死后续交互。
3. **用独立代际隔离异步切场与结算**：会话、世界与异步请求使用独立身份；离开或重载前先失效请求代际再释放资源，晚到回调在提交前校验代际。重试复用同一业务结算 ID，由经济或保存所有者在提交边界去重。
4. **镜头与可玩交互边界处理**：镜头切换核对起止姿态、短弧转向、步长及尚未就绪时的第二次输入中断；分别测试实时交互与固定路线回放（如 `HomeTour` 无头驱动同一固定步）。门窗半开、反锁、猫眼须覆盖保存恢复及退离门扇扫掠区。
5. **保持状态提交串行可控**：后台仅准备不可变加载结果，在主模拟线程统一提交；测得真实阻塞前不引入并发状态修改。

## 质量检查与验收

- 运行输入、角色、步行与香洲玩法回归：
  ```bash
  ctest --preset debug --no-tests=error -R '^(xiangzhou\.(quests|character|vehicles|profile)|HomeControls)'
  ```
- 结合 SDL3 真实路径与固定 tick 夹具（[输入事件](../../../tests/tests_input.cpp)、[窗口](../../../tests/platform.cpp)、[输入夹具](../../../tests/home_controls.cpp)、[香洲角色测试](../../../tests/xiangzhou_character.cpp) 与 [跨地表运行](../../../tests/planet_civilization.py)），覆盖零步/补步、同 tick 互斥事件、焦点丢失、过期回调、取消重试与双击确认，验证业务副作用唯一且拒绝有反馈。

## 常见错误

- 在 SDL 窗口回调中直接修改权威世界状态。
- 取消异步加载或切换镜头后未校验代际，被晚到结果覆写新会话。
- 仅靠 UI 禁用按钮代替提交边界的业务去重。
- 把香洲或聚落的就业/人口规划容量当作已落地的职业与工资结算逻辑。

## 参考资料

- [Open Game Skills 会话契约](https://github.com/jammyfu/open-game-skills/blob/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/game-state-flow/SKILL.md)
- [OMG 持久化技能](../save-persistence/SKILL.md)
