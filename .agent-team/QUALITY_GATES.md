# 质量门禁

上线或进入主分支前，验收对象是同一候选。可用提交 SHA 或可复算的文件快照摘要定位。记录运行环境、命令、观察值、结果和证据引用。

| ID | 门禁 | 最低证据 |
| --- | --- | --- |
| build | 编译 | 对受影响目标执行 CMake 配置和构建，GLSL 改动包含 Vulkan 1.3 SPIR-V 验证。 |
| test | 自动化测试 | 独立测试工程师执行相关 CTest 或可重放任务用例，保存实际用例及失败。图形和玩法另验运行时，图形保留目视证据。 |
| static | 静态检查 | Git 空白诊断和现有编译警告。按模块选择 clang-tidy、Vulkan 验证、技能结构与链接检查等，记录实际覆盖。 |
| interface | 接口兼容 | 对照公共头、调用者、构建入口和历史输入。受影响的存档、资源、着色器接口和窗口环境需相应验证。 |
| review | 代码审查 | 独立审查发现和修复复核，附候选及结论。 |
| performance | 性能 | 影响热路径、预算或资源消耗时，用固定场景和测试条件对比基线。 |

build、static、interface、performance 在范围确实不涉及时可记 not-applicable 并给具体证据。test 和 review 始终需要实际结论与人员。failed 或 unverified 不能视为完成。实现者可以自测，签核由不同执行者完成，QA 与审查也分别签名。工具检查账本字段和自审冲突，验收者核对身份和结果原件。

基础引擎验证入口：

    cmake --preset debug
    cmake --build --preset debug
    ctest --preset debug --output-on-failure
    git diff --check

Studio 变更另运行：

    python3 tools/validate_studio.py --codex --codex-roles
    python3 -B -m unittest discover -s tests -p test_studio.py

行为用例与静态校验各自留证。选择与当前改动相关的压力、资源不足、并发和恢复场景。硬件实测需记录驱动和设备，缺测保留在证据里。
