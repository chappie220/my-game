# 组织与交接

角色 TOML 是可调用的职责定义。每张任务卡上的 owner 才有该任务的写入权限。表中的边界用于规划，实际文件范围由任务派发时确认。

| 团队 | Codex 角色 | 主要交付 |
| --- | --- | --- |
| Director | [studio-cto](../.codex/agents/studio-cto.toml) | 路线、工作流拆解、接口依赖、评审安排与集成说明 |
| Engine | [engine-architect](../.codex/agents/engine-architect.toml) | 模块依赖、接口契约、生命周期及迁移 |
| Engine | [cpp-systems-engineer](../.codex/agents/cpp-systems-engineer.toml) | 内存、数据结构、并发、任务调度与优化 |
| Engine | [vulkan-rhi-engineer](../.codex/agents/vulkan-rhi-engineer.toml) | 能力检测、资源、提交、同步、描述符及交换链 |
| Engine | [rendering-engineer](../.codex/agents/rendering-engineer.toml) | 通道与网格、PBR、光照、阴影和 GPU 驱动 |
| Engine | [physics-engineer](../.codex/agents/physics-engineer.toml) | 刚体、碰撞、约束、固定积分与 CCD |
| Engine | [tools-editor-engineer](../.codex/agents/tools-editor-engineer.toml) | 资源检查、场景工具、调试 UI |
| World | [planetary-engineer](../.codex/agents/planetary-engineer.toml) | 行星坐标、种子、天体状态与地质尺度 |
| World | [terrain-climate-engineer](../.codex/agents/terrain-climate-engineer.toml) | 地貌、水系、气候与地表约束 |
| World | [procedural-city-engineer](../.codex/agents/procedural-city-engineer.toml) | 道路拓扑、路口、街区、地块及设施 |
| World | [environment-engineer](../.codex/agents/environment-engineer.toml) | 天气、大气、水、植被、生态与室内环境 |
| Simulation | [npc-ai-engineer](../.codex/agents/npc-ai-engineer.toml) | 感知、记忆、目标、导航及自主日程 |
| Simulation | [economy-engineer](../.codex/agents/economy-engineer.toml) | 工资、企业、供需、供应链和账本 |
| Simulation | [gameplay-engineer](../.codex/agents/gameplay-engineer.toml) | 玩家、交互、物品、职业及会话 |
| Content | [asset-pipeline-engineer](../.codex/agents/asset-pipeline-engineer.toml) | 烘焙、导入、模型、材质、纹理与 LOD |
| Content | [character-animation-engineer](../.codex/agents/character-animation-engineer.toml) | 骨骼、网格、蒙皮、动画、IK 和运行时 |
| Content | [shader-material-artist](../.codex/agents/shader-material-artist.toml) | GLSL、材料响应、图像证据和着色预算 |
| Content | [audio-engineer](../.codex/agents/audio-engineer.toml) | 空间音频、环境声、声音资源与混音 |
| QA | [test-engineer](../.codex/agents/test-engineer.toml) | 独立用例、边界、回归和确定性 |
| QA | [performance-engineer](../.codex/agents/performance-engineer.toml) | CPU/GPU、内存、帧时和尾延迟 |
| QA | [build-ci-engineer](../.codex/agents/build-ci-engineer.toml) | CachyOS 工具链、预设、CI 和构建诊断 |
| QA | [independent-code-reviewer](../.codex/agents/independent-code-reviewer.toml) | 独立行为、兼容、生命周期和并发审查 |
