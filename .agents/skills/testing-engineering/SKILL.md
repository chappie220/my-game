---
name: testing-engineering
description: 为 OMG 独立设计和执行单元、运行时、确定性及回归验收。用于选择 CTest 用例、Sanitizer 和带可重复判据的测试夹具。
---

# 测试工程

## 适用与边界

从公开入口验证基础系统、图形运行时和生成系统的行为。性能预算与图像目视分别由对应负责人验证。评估技能时，分别记录结构、客户端识别、路由判断和实作结果。

查看 [目标与标签](../../../CMakeLists.txt) 以及 [基础目标](../../../engine/foundation.cmake)。先构建再以 `ctest --preset release -N` 核对发现结果。过滤用例附加 `--no-tests=error`。使用无头测试，Vulkan 设备与验证层可用时显式配置 `cmake --preset release -DOMG_GRAPHICS_TESTS=ON`，执行 `cmake --build --preset release` 与 `ctest --preset release -L gpu --no-tests=error`。普通配置默认关闭图形测试，记录缓存开关。聚落验收分别测 [跨区域运行](../../../tests/planet_civilization.py)、[都市圈导出](../../../tests/metropolitan.py)、[球面与连续性](../../../tests/metro_planning.cpp) 和 [分页](../../../tests/metro_stream.cpp)。

步行与门窗优先用 `cmake --build --preset release --target omg_runtime omg_home_tests`，随后执行 `SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy build/release/omg_home_tests`。开启图形测试后执行 `ctest --preset release -R '^runtime[.]interiors$' --no-tests=error --output-on-failure`。用 [无头路线](../../../tests/home_graphics.py) 对照门锁和玻璃角度恢复、猫眼、遮挡、受阻与 WAV 的模拟步数。奇数尺寸要跨提示淡出连续回读。单帧终点图不覆盖完整动作。

检查玻璃与门灯时，以 `--route frontage --building 6420633451704098691` 在同一时间比例抽样。白天与黄昏要分别检查，画面差异与终点姿态应分开记录。回归看局部亮度偏差、门灯可见性和实际画面。静止读档和刚结束步行时的瞬时眼高可能不同，像素对照必须用同一种方式到达机位。可用独立构建暂时关闭过渡重建，确认相同用例能检出覆盖噪点。

## 约束

复用 C++23 和 GoogleTest，用 CMake + Ninja 的原生 CachyOS 预设，渲染集成走 SDL3 / Vulkan 1.3。固定随机种子、模拟时间步和输入事件。用受控调度和显式信号覆盖并发路径，避免以固定睡眠作为正确性的前提。

## 流程与实现

1. 读用户目标、接口契约和相关现有测试。写明输入、判据、失败应答和运行前置条件。先让回归用例能在旧行为下失败，再执行修复版。
2. 从已有的 [基础测试](../../../tests/foundation_tests.cpp)、[渲染图测试](../../../tests/test_render_graph.cpp) 或 [窗口图形运行测试](../../../tests/graphics.py) 选择最小层级，并至少通过一个正常调用入口复测。优先测试输出、状态和所有权，用可观测注入点控制异常、取消和分配失败。
3. 对序列敏感的系统用正序、逆序、并行、卸载重载四条路径校验稳定 ID、边界与业务不变量。先规定逐位一致的范围和浮点容差。对有限资源验证失败后对象仍可销毁，重试只发布一次。
4. 从仓库根目录运行以下命令。变更内存生命周期或并发时，分别用 [ASan 与 TSan 预设](../../../CMakePresets.json) 重复相关命令。图形回归使用 `--headless`，不要反复在用户桌面启动窗口。验证层与 Vulkan 设备按 [环境说明](../../../README.md) 运行。

    cmake --preset debug
    cmake --build --preset debug
    ctest --preset debug --no-tests=error --output-on-failure

5. 验收者对准候选提交或固定文件摘要，保存命令、设备、预设、退出码、实际执行数、错误样本和缺测原因。图形回读语义及目视另作记录。

## 质量检查与验收

首次失败易于局部重现，日志有种子、用例名或资源 ID。至少有正常、边界和失败回滚用例，改变异步路径时验证取消后的回调。当前范围内的 CTest 通过，缺少兼容的 Vulkan 设备或验证层时明确对应缺测与影响。

## 常见错误

匹配表达式选中零条测试、仅对私有函数断言而错过入口断线、用单一无竞争调度证明线程安全、用像素分数替代目视、用格式校验推断模型会正确执行任务。

## 参考资料

- [OMG 质量门禁](../../../.agent-team/QUALITY_GATES.md)
- [GoogleTest 参数化测试](https://google.github.io/googletest/advanced.html#value-parameterized-tests)
- [上游触发评估脚本](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/scripts/run-trigger-evals.py)
