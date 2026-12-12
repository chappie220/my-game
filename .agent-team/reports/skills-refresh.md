# OMG-STUDIO-002 技能复验

候选 `1057cf339b35247488e58344bb41b9d42176524343030f6a6cd177af6a569a47`，相对 `aef7848`。2026-12-12 在 CachyOS 上由 studio-cto 更新仓库内 21 个技能、路由和校验工具。保留项目角色、上游来源与权限配置。验证入口为 [路由表](../../.agents/skills/omg-skill-router/references/routes.md) 和 [都市圈诊断](../../.agents/skills/procedural-city/references/metropolitan.md)。

## 实现与自测

- 按源码修正行星寻址、地表接触、气候推进、任务依赖、资源共享、配方和修改、各级流送及渲染图的现状。区分规划输出、任一页几何和实机回读。
- 逐目录执行 skill-creator 的 quick_validate.py，21/21。验证脚本的 PyYAML 仅放在本机构建目录中，未增加项目依赖。
- `python3 tools/validate_studio.py --codex --codex-roles` 发现并启用 21 个项目技能，列出 22 个角色，项目并发上限 3。Codex 输出两条插件图标路径警告，未影响技能识别。项目技能未声明图标。
- `python3 -B -m unittest discover -s tests -p test_studio.py` 12/12，含路由表字段、未登记引用、代码示例不能填补缺项、CTest 正则与本地链接。原路由只将 planetary-generation 作为次选，现有球面度量与寻址直接入口。
- `python3 -B .agents/skills/world-streaming/tests/streaming_fixture.py` 3/3，添加 `--without-completion-guard` 后迟到 A 的旧结果覆盖新版，按预期失败。两种行为均有实测。

## 独立测试

test-engineer 在独立目录 metro-skills-check 依照更新后的指引处理广州与香洲面积、跨区变化的实际请求。选中 procedural-city，按条件使用 planetary-generation 和 procedural-generation。首轮候选 `8de3fc5` 完成 Release 构建，都市圈 CTest 21/21、更宽的聚落筛选 65/65。额外按球面面积微元积分，广州 1431.88125 km²，香洲 147.35052 km²。跨区街边分别 1221、169 条。两地合计 12510 次前进和折返选页检查。GTX 1050 Ti 实跑香洲街景 8 帧，回读 960×640，目检首个就绪帧。这个单帧步骤不能证明运动过程中画面连续。

在 metro-skills-final 核实最终候选与首轮候选 C++、CMake、运行时和都市圈测试无变化。重跑最新 Studio 检查和 12 项单测、4 项定向 C++ 回归。倒序复用同一二进制导出两地，稳定字段相同。global 省略面积成功，显式填 0 的三个选项分别被拒。角色、首读、可选、漏标反例均被拒绝。两组复验日志已在本机归档至 `build/evidence/retired/metro-skills-check/qa/` 和 `build/evidence/retired/metro-skills-final/qa/`。

## 独立审查

independent-code-reviewer 初审发现省略外侧竖线和代码示例导致漏检、面积零值说明歧义、回读帧选择和渲染图排序描述过期。已按实际行为修正。最终候选复验变形表格、错误角色、无效分隔符、缺少主技能、跨列误填、内联代码与路径，Git 空白诊断、静态检查、10 项只读单测及流送夹具通过。审查结论通过。此候选未改运行时热路径。
