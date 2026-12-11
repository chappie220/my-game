# Studio 首批验收记录

2026-12-11，基线为 `bace260f424d48b636485303e9950f4c94cfc5a1`，受验实现为 `f30416fe786e5b4e6300e0dc6f777f4898fcae6a`。本记录及任务状态在受验实现之后登记。

## Codex 与工作区

| 验证 | 观察结果 |
| --- | --- |
| 本机环境 | CachyOS x86_64，Codex CLI 0.177.0-alpha.2.1，Python 3.14.10，Clang 23.1.5，CMake 4.5.1，Ninja 1.13.2 |
| 技能发现 | 本地 app-server 的 skills/list 返回 21 个启用的项目技能，全部路径和描述与仓库匹配。config/read 返回项目上限 3。宿主插件报两条图标路径警告，目录查询无技能错误 |
| 角色发现 | 本地 CLI 使用 multi_agent_v2 的 prompt-input 探针，原生 spawn_agent 角色选择器列出全部 22 项项目角色。探针检查工具目录 |
| 实际委派 | 三个并行工作项分别审查上游并编写引擎和世界技能。第二批将独立路由测试、代码审查及来源复查交给不同子代理。当前桌面会话的 spawn_agent 只接受任务名与说明，独立验收按 TOML 角色职责委派，通过该会话验证真实并行协作 |
| Worktree | 两个独立 Git 分支 codex/studio-route-qa 与 codex/studio-gate-qa 创建于单独路径并已附加到当前聊天。两边对同一候选执行验收，分别生成流送夹具与构建日志，未改动跟踪文件；主工作区使用独立构建目录 |
| 后续缺测 | 通过原生角色选择器启动子代理并验证角色指令注入尚待支持该选择器的实际会话复测。角色按任务启动和结束。当前技能模型实测限于下列场景 |

[Codex 技能发现接口](https://learn.chatgpt.com/docs/app-server#skills) · [Codex 自定义子代理](https://learn.chatgpt.com/docs/agent-configuration/subagents#custom-agents) · [Codex Worktree](https://learn.chatgpt.com/docs/environments/git-worktrees)

## 独立路由与行为验收

三个路由判断均通过。测试采用公开任务描述和当前仓库入口，判断输入、主责、接口依赖与合适的验收组合。

| 输入 | 路由观察 | 产品验证入口及前置 |
| --- | --- | --- |
| 逆序加载时跨立方体面峡谷断开，并行加载性能需保持 | 行星与地形负责人先确认跨面地址、共享输入和峡谷数据，图形接缝再读地表技能。流送负责人在发布版本不一致时加入。性能工程师独立采样 | OMG-WORLD-001 先验证正逆序、并行与重载的相邻块。立方体面峡谷与产品流送入口仍待实现 |
| 窗口恢复后第一次呈现同步出错 | RHI 工程师追踪恢复、图像获取、提交、呈现和旧交换链寿命。图依赖有证据时由渲染工程师加入 | 现有 runtime.graphics 能跑恢复回归。目标问题仍需设备、驱动、SDL 后端及 VUID |
| 结算提交后重启再试出现重复发放 | 架构师负责原子提交及恢复，玩法工程师负责稳定结算 ID 和发放语义，涉及账本时加入经济工程师 | 以 OMG-WORLD-002 为存储前置，从耐久提交前后和响应前恢复。持久化和物品结算入口仍待实现 |

[流送夹具](../../.agents/skills/world-streaming/tests/streaming_fixture.py) 由独立测试工程师按技能说明编写并执行。真实线程受事件控制，使 B、A(v2)、A(v1) 按预定顺序完成。唯一有效发布为 B 和 A(v2)。A(v2) 在单项预算耗尽时被拒绝，释放预算后可重试，旧回调和重复回调均被丢弃。三类无效请求保留活跃预约。压力用例运行 256 轮，得到 2,048 次可重试拒绝和 256 次唯一发布，条目峰值 1/1，结束 0/1。

## 门禁与复跑

| 门禁 | 结果 |
| --- | --- |
| 编译与自动化 | 主工作区 Debug 桌面配置通过 6 项 CTest，其中含 SDL 输入及 Vulkan 图形回归。独立审查 Worktree 的干净图形 Debug 构建完成 29 步，6 项 CTest 均通过。使用 NVIDIA GeForce GTX 1050 Ti，设备 API 为 Vulkan 1.4.312，运行时请求核心和同步验证 |
| Studio 结构与行为 | 10 项看板、角色、技能、依赖、路径冲突和签核回归通过。三个流送夹具用例通过。关闭代际提交检查时，晚到 A(v1) 覆盖 A(v2) 的断言按预期失败 |
| 静态与接口 | Git 空白检查通过。独立审阅现有接口入口后，确认引擎、游戏、着色器、CMake 和构建预设范围无差异。首批 21 项技能均检查 frontmatter、适用范围、流程、验收、常见错误和链接 |
| 源码和许可证 | 审查三个指定上游的历史快照、文件声明与脚本副作用。独立来源审查确认固定链接和采用清单，随复核补齐 OGS API 调用条件、ECC 写协调文件的路径和 Recast 引用。完整记录见 [上游研究](../../docs/studio/open-source-research.md) |
| 独立代码审查 | 固定候选收到通过结论。第一版的签核空格绕过、Review 缺固定候选、两个世界任务缺 CMake 写入范围均已修复并复核 |
| 性能 | 此次交付为项目协作和技能验证。夹具采集条目压力计数，产品 CPU/GPU 字节预算和帧时留到对应功能切片实测 |

从仓库根目录运行：

    python3 tools/validate_studio.py --board --codex --codex-roles
    python3 -B -m unittest discover -s tests -p test_studio.py
    python3 -B .agents/skills/world-streaming/tests/streaming_fixture.py
    cmake --preset debug -DOMG_GRAPHICS_TESTS=ON
    cmake --build --preset debug
    ctest --preset debug --output-on-failure

故障对照为在流送夹具命令末尾添加 --without-completion-guard。预期退出 1，报告晚到回调覆盖。独立 Worktree 的原始日志位于各自的 build/studio-qa。下一阶段见 [任务账本](../tasks.toml) 和 [阻塞记录](../BLOCKERS.md)。
