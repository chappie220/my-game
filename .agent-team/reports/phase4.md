# Phase 4 行星基础验收

2026-12-12，main 基线 1bbba51，源码候选 SHA-256 为 `a47d35b03bdde6b6ef31a3928c9aa1013b529ddcc4a884a3f6039d34d3b08995`。此值定位本地源码快照，不含文档或工作产物。仓库根目录用 Bash 复算。

```bash
git ls-files --cached --others --exclude-standard -z -- CMakeLists.txt engine game shaders tests tools | sort -z | while IFS= read -r -d '' file; do if test -f "$file"; then sha256sum "$file"; fi; done | sha256sum
```

## 接入与复核

基线 Debug 14/14 通过。检查 Application、TaskSystem、ResourceManager、Scene、ECS、Transform、Camera、网格材质、Render Graph、RHI 及验证回读。复用原有光照阴影和窗口生命周期，增加网格预上传租约、设备本地几何与反向深度。独立工作树 codex/p4-lod 负责坐标与选择，codex/p4-terrain 负责地貌网格与碰撞，codex/p4-stream 负责调度与缓存。studio-cto 负责接口、集成、运行时、GPU、持久化与复测。未执行分支合并。

| 门禁 | 证据 |
|---|---|
| build | Clang 23.1.5、C++23、Ninja，Debug、Release、ASan、TSan 构建。着色器由构建脚本编译和验证。Release、ASan、TSan 各 31/31 CPU CTest。 |
| test | test-engineer 独立 Debug 目录，最终增量构建 9 步，CTest 34/34 用时 17.43 s，含 3 项 GPU。额外 1224 次跨面细粗边查询，最大两侧高度差 1.338×10⁻⁹ m，近地视觉与碰撞差 4.096×10⁻⁷ m。见本机 build/p4/qa/ctest2.log 与 edgecheck2.log。 |
| static | git diff --check，无新增构建警告。核心与同步验证在所测场景未报告 Vulkan 错误。图形驱动 LSan 的既有问题另见 Phase 2，本轮 sanitizer 仅覆盖 CPU。 |
| interface | 原场景和窗口回归、远原点图像、跨面、同组上传、错误种子与损坏回退。最终 Release 实跑存档 revision 1→2，两次图像相同，错误种子返回 1 且两槽未变。破坏最新槽后回退重存，图像相同。 |
| review | independent-code-reviewer 在 2f2a7cad 上发现折返过期网格、极区航向存取和极小半径溢出。a47d35b0 复审通过。加入 ReturnBeforeUploadKeepsFooting 及半径边界测试。跨极移动后读档方向未专项自动化。 |
| performance | performance-engineer 在同机复测三版及 60 FPS 换区。见[结果与统计口径](../../docs/PERFORMANCE.md)。本机 build/p4/bench/verified/results.json。 |

## 回读与边界

GTX 1050 Ti，580.196.07，960×640，种子 74821，着色器清单 SHA-256 `ae345cce2f599301440e6817b1a884944f989014195e83e5415289c3b91b78ab`。按[运行方式](../../docs/WORLD_GENERATION.md)逐站 --validation --frames 4。以下为首个完整视图 PPM 无损转换，像素已比对。

| 画面 | 观察 |
|---|---|
| [整球](../../docs/images/planet-globe.png) | 大陆、冰区与海面高光可辨。另查赤道、高纬、南北极，南极有点状杂色，海岸有锯齿。 |
| [跨面](../../docs/images/planet-edge.png) | 沟谷连续，抽查未见穿洞。三面角当前落在海上。另查山地、峡谷、高原、平原、步行和海岸。近地细节有限。 |
| [山地调试](../../docs/images/planet-debug.png) | 粗细边界随地形延伸，层级颜色可辨。已生成 build/p4/debug.svg。 |

步行采用角色实体与三角形接触，脚本两轮各走 29.8 m。跨面轨迹从 4 至 0。未覆盖长时间人工游玩、全部地貌和硬件。切换时可能有高度跳变，未做时间渐变。检查点覆盖探测状态，OMG-WORLD-002 的地形修改与迁移仍开放。Phase 5 的演化、排水与气候仅列入[路线图](../../docs/ROADMAP.md)。
