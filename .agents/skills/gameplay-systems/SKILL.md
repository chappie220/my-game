---
name: gameplay-systems
description: 实现 OMG 的玩家控制、交互和会话状态。适用于暂停恢复、失效交互、异步场景切换或重复结算。
---

# 玩法状态与交互

## 适用与边界

适用于输入、镜头、交互、暂停、会话和玩家状态。将 [RuntimeConfig](../../../game/runtime/runtime.hpp) 与 [运行循环](../../../game/runtime/runtime.cpp) 分开检查。地表探索已由 [planet::Session](../../../game/runtime/planet_session.cpp) 和 [Expedition](../../../engine/persistence/planet_state.hpp) 维护。聚落查看器读 [SettlementView](../../../game/runtime/settlement_view.cpp)，都市圈镜头读 [metro::View](../../../game/runtime/metro_view.cpp)。就业容量不代表已实现职业、背包或工资结算。

镜头切换检查起止姿态、短弧转向、时间步与插值中断，覆盖尚未就绪时的第二次输入。分别测试交互路径和固定路线回放。用 [输入事件](../../../tests/tests_input.cpp)、[窗口](../../../tests/platform.cpp) 与 [跨地表运行](../../../tests/planet_civilization.py) 定位输入丢失或瞬移。

局部街区的 [步行会话](../../../game/gameplay/neighborhood.cpp) 由 `--play` 进入。[View](../../../game/runtime/home_view.cpp) 锁存 SDL 事件，[Tour](../../../game/gameplay/home_tour.cpp) 在无头环境驱动同一固定步。先按 [门窗交互](../../../game/gameplay/door_controls.cpp) 区分朝向、距离、所在房间、供电与锁舌状态，再核对意图、执行进度和音效事件。用 [输入夹具](../../../tests/home_controls.cpp) 验证零步、补步和失焦。半开、反锁与猫眼应覆盖保存后恢复以及退离门扇扫掠区。

## 约束与工作流程

1. 从 [参数入口](../../../game/runtime/main.cpp)、[窗口实现](../../../engine/platform/window.cpp) 和 [帧时钟](../../../engine/core/frame_clock.hpp) 追踪输入与 tick。草拟源状态、事件、前置条件、目标状态和副作用。暂停、窗口失焦和世界卸载各自定义持有输入、播放和模拟的行为。
2. 以 C++23 值对象表示意图，把输入转换与游戏权威状态更新放在不同边界。世界 tick 开始时按稳定顺序消费命令。在查询与实际提交之间重新校验实体代际、距离或前置条件，失效后仍能继续交互。
3. 会话、世界与异步请求使用各自明确的身份。离开和重载时先失效请求代际，再释放持有的资源。晚到结果在提交前验证代际。重试一次可复用同一业务结算 ID，由经济或保存所有者在自己的提交边界去重。
4. 单 tick 消费 m 条命令是 O(m)，队列空间随保留条目线性增长。为状态准备不可变的后台加载结果，在主模拟线程提交；在测到阻塞之前保持状态转移串行。

## 验收与常见错误

运行 SDL3 下的真实用户路径，并用固定 tick 的自动夹具重放正常进入、同 tick 的互斥事件、焦点丢失、过期资源回调、取消后重试与两次确认。业务副作用只有一个，所有拒绝均有明确反馈。常见错误有直接让窗口回调改变世界、取消后忽略晚到结果，以及将按钮禁用当作持久化去重方案。

## 参考资料

- [Open Game Skills 会话契约](https://github.com/jammyfu/open-game-skills/blob/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/game-state-flow/SKILL.md)
- [OMG 持久化技能](../save-persistence/SKILL.md)
