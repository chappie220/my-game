# 按实际交付路由

| 触发条件 | 主角色 | 首读技能 | 按条件加入 |
| --- | --- | --- | --- |
| 跨引擎模块的生命周期、公开接口或依赖方向 | `engine-architect` | `engine-architecture` | 多所有者交接由 `studio-cto` 协调 |
| 句柄、PMR、任务等待、并发关闭 | `cpp-systems-engineer` | `cpp23-engineering` | 测性能或运行独立测试时找对应 QA |
| 交换链、屏障、GPU 生命周期、队列 | `vulkan-rhi-engineer` | `vulkan-rhi` | 修改图的通道依赖时补 `render-graph` |
| 通道调度、光照、阴影、PBR、GPU-driven、GI | `rendering-engineer` | `render-graph` | 材质方程、GLSL 或着色输入补 `shader-engineering`。硬件同步补 `vulkan-rhi` |
| GLSL、材质响应、人类皮肤/毛发着色、AgX/SSSSS 与色彩空间 | `shader-material-artist` | `shader-engineering` | 通道附件与布局变更交给渲染和 RHI 所有者 |
| 碰撞、刚体、接触、连续检测 | `physics-engineer` | `physics-simulation` | 部署到游戏交互时加入 `gameplay-engineer` |
| 跨立方球面寻址、球面度量与局部切平面 | `planetary-engineer` | `planetary-generation` | 高程场由 `terrain-geology` 诊断，几何裂缝查 `terrain-surface` |
| 分块种子、跨块重现或稳定 ID | `planetary-engineer` | `procedural-generation` | 球面地址、全球采样及跨面边界补 `planetary-generation` |
| 山脉、峡谷、河网、侵蚀或地表网格 | `terrain-climate-engineer` | `terrain-geology` 或 `terrain-surface`，按是否改变底层地质选取 | 行星坐标边界再加 `planetary-engineer`。性能承诺再加 `performance-engineer` |
| 温湿、风场、气候，或与天气、植被、水体的交接 | `terrain-climate-engineer` | `climate-simulation` | 消费气候场的生态、天气和室内行为由 `environment-engineer` 负责 |
| 块的异步调度、滞后发布、驻留预算 | `cpp-systems-engineer` | `world-streaming` | 生成结果边界交给生成所有者。落盘交给持久化负责人 |
| 全球聚落、都市圈、建成面积和区域风貌过渡 | `procedural-city-engineer` | `procedural-city` | 球面误差补 `planetary-generation`。跨区重建补 `procedural-generation`。证实页切换导致跳变再读 `world-streaming` |
| 同地理位置在缩放或移动后几何闪断 | `cpp-systems-engineer` | `world-streaming` | 固定内容仍有缝时查 `terrain-surface`。颜色和阴影不同步时查 `shader-engineering` |
| 城乡农业、人口岗位、产业与公共设施规划 | `procedural-city-engineer` | `procedural-city` | 水量输入查 `climate-simulation`。交易和已雇佣个体交 `economy-engineer` |
| 路网、路口、地块和聚落 | `procedural-city-engineer` | `procedural-city` | 真实可行驶几何或冲突地表约束分别加入物理或地形负责人 |
| 存档、迁移、断电、增量持久化 | `engine-architect` | `save-persistence` | 结算后重试由 `economy-engineer` 或 `gameplay-engineer` 提供语义输入 |
| 导入、glTF/GLB 角色、PBR 纹理、烘焙、资产验证、LOD 发布 | `asset-pipeline-engineer` | `asset-pipeline` | 工具界面交给 `tools-editor-engineer`。骨骼和根运动交给 `character-animation-engineer` |
| NPC 记忆、日程、路径、意图与交互 | `npc-ai-engineer` | `autonomous-npc` | 录入工资、账本、生产链时加入 `economy-engineer` |
| 入户、门窗、楼梯与室内步行 | `gameplay-engineer` | `gameplay-systems` | 平面和入口高差查 `procedural-city`，旋转扫掠查 `physics-simulation`，跨会话恢复查 `save-persistence`，门扇材质和光照查 `shader-engineering` |
| 会话、玩家控制、角色捏脸、背包、交互、职业玩法 | `gameplay-engineer` | `gameplay-systems` | 经济规则交给 `economy-engineer`。存储涉及 `save-persistence` |
| 更新项目技能、路由和角色发现 | `studio-cto` | `testing-engineering` | 按行为验证真实调用。独立复核读 `code-review` |
| 音频设备、空间混音与欠载 | `audio-engineer` | 读取角色契约、现有平台接口与 SDL3 文档 | 声源、区域天气输入由 `environment-engineer` 提供 |
| CPU/GPU/内存回归、长尾和容量 | `performance-engineer` | `performance-analysis` | 确认归因后让热点代码的所有者实现 |
| 构建、预设、着色器构建、CI | `build-ci-engineer` | `testing-engineering` | 按错误调用链引入实现负责人 |
| 复测和审查 | `test-engineer`、`independent-code-reviewer` | `testing-engineering`、`code-review` 分别按需 | 画质找具备设备条件的验收者 |
| 文档增补或研究 | 对应接口的系统负责人 | 对应技能和现有项目文档 | 跨团队设计决策交 `studio-cto` |

角色和技能标识用行内代码标记。路由后才读专业技能全文。专门技能尚未出现时，先由角色读现有本地接口和有来源记录的参考。角色兼任时，保持实现、独立测试与审查的职责分离。
