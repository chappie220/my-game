---
name: testing-engineering
description: 为 OMG 独立设计和执行单元、运行时、确定性、Sanitizer 及图形回读回归验收。用于选择 CTest 用例、构造可重复测试夹具与记录缺测。
---

# 测试工程

## 适用与边界

- **触发条件**：为引擎基础系统、程序生成、持久化、玩法或 Vulkan 无头运行时设计回归用例、执行独立验收及 Sanitizer 排查。
- **不适用**：性能归因交 `performance-analysis`，纯代码静态审查交 `code-review`，目视画质最终签核由具备显示条件的验收者完成。
- **构建与发现入口**：先查 [构建目标](../../../CMakeLists.txt)、[基础目标](../../../engine/foundation.cmake)、[可步行与香洲目标](../../../game/settlement/walkable_targets.cmake) 和 [CMake 预设](../../../CMakePresets.json)；始终用 `ctest --preset <preset> -N` 确认匹配，并附加 `--no-tests=error` 防空跑。

## 执行流程

1. **先立判据再写复现**：从需求与契约明确输入、精确判据、失败应答与前置条件；先确认回归用例在旧实现上稳定失败，再验证修复版本。
2. **选最小层级并打通公开入口**：从 [基础测试](../../../tests/foundation_tests.cpp)、[渲染图测试](../../../tests/test_render_graph.cpp) 或 [窗口图形测试](../../../tests/graphics.py) 选最小夹具，并至少通过一个公开运行时/CLI 入口复测。固定随机种子、模拟步长与事件流，用受控调度和显式信号测并发，禁用 `sleep` 作为同步前提。
3. **四路径验证顺序敏感系统**：对生成、流送与持久化系统执行正序、逆序、并行、卸载重载验证稳定 ID、边界与业务不变量；明确逐位一致范围与浮点容差，验证失败后对象可安全析构且重试仅发布一次。
4. **按作用域执行 CTest 与 Sanitizer**：
   ```bash
   cmake --preset debug && cmake --build --preset debug
   ctest --preset debug --no-tests=error --output-on-failure
   # 纹理契约、glTF 角色与香洲核心回归
   ctest --preset debug --no-tests=error -R '^(texture\.contract|gltf_character|xiangzhou\.(quests|character|vehicles|survey_anchor|profile))$'
   # GPU 无头图形回归（需 Vulkan 1.3 设备与验证层，见 README.md）
   cmake --preset release -DOMG_GRAPHICS_TESTS=ON && cmake --build --preset release
   ctest --preset release -L gpu --no-tests=error --output-on-failure
   ```
   - 内存生命周期或并发改动必须重跑 `asan` / `tsan` 预设。
   - 聚落与都市圈分别核对 [跨区域](../../../tests/planet_civilization.py)、[都市圈导出](../../../tests/metropolitan.py)、[规划连续性](../../../tests/metro_planning.cpp) 与 [分页](../../../tests/metro_stream.cpp)。
   - 步行与门窗先跑 `SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy build/release/omg_home_tests`，再跑 `runtime.interiors` 与 [无头路线](../../../tests/home_graphics.py)；检查玻璃与门灯时以 `--route frontage --building 6420633451704098691` 分白天/黄昏、同到达方式抽样，奇数尺寸跨提示淡出连续回读。
5. **留存可复算证据**：对准候选提交哈希记录命令、预设、设备/驱动、退出码、实际执行用例数、失败种子/ID 与缺测原因；图形回读与目视结论分开记录。

## 质量检查与验收

- 首次失败可局部复现且日志包含种子、用例名或资源 ID；至少覆盖正常、边界和失败回滚路径，异步改动额外覆盖取消后晚到回调。
- 目标范围内 CTest 全部通过且无 0 用例匹配；缺少 Vulkan 设备或验证层时显式记录缺测及影响范围，详见 [环境说明](../../../README.md)。

## 常见错误

- 正则匹配选中 0 条测试却误报通过（未加 `--no-tests=error`）。
- 仅测内部私有辅助函数而遗漏公开入口断线，或用单次无竞争调度宣称线程安全。
- 用整图平均像素差替代局部目视验收，或混用不同到达路径（静止读档 vs 步行结束）的眼高做像素对照。
- 用格式校验通过推断运行时行为已验证，或评估技能时未区分结构、发现、路由与实作。

## 参考资料

- [OMG 质量门禁](../../../.agent-team/QUALITY_GATES.md)
- [GoogleTest 参数化测试](https://google.github.io/googletest/advanced.html#value-parameterized-tests)
- [上游触发评估脚本](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/scripts/run-trigger-evals.py)
