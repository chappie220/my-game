---
name: shader-engineering
description: "实现与验证 OMG GLSL/SPIR-V 的管线输入、坐标、PBR 材质、光照、阴影、采样和颜色编码，排查可见渲染缺陷。"
---

# 着色器工程

## 适用范围与约束

用于新增或修改 GLSL 通道、纹理和材质接口，排查着色黑屏与光照异常。通道之间的资源依赖交给 Render Graph，布局迁移与 GPU 生命周期交给 Vulkan RHI。用 CMake 的 `glslc` 与 `spirv-val` 入口输出 Vulkan 1.3 目标。当前场景使用直接定向光、金属度/粗糙度模型和阴影图；[渲染说明](../../../docs/RENDERING.md) 记录真实覆盖范围。

先检查 [变体构建与接口验证](../../../tools/shader_build.py)、[帧与 Draw](../../../engine/renderer/frame.hpp) 以及 [GPU 打包](../../../engine/rhi/vulkan/scene_gpu.cpp)。修改覆盖编码时同步 [公共覆盖函数](../../../shaders/common/coverage.glsl)、材质与 [阴影片元](../../../shaders/shadow/coverage.frag)。半开区间要覆盖全域且交集为空，过渡折返也要检查。核对 blendSphere 和 position 的相机相对原点与单位。普通管线、地表调试和过渡管线分别回读。

都市圈的 [建筑外壳](../../../engine/settlement/buildings.cpp) 和 [材质片元](../../../shaders/material/mesh.frag) 共用窗格编码。surfaceData.y 为负时，x 为负表示实物玻璃，非负表示代理墙面。先按 [Envelope 回归](../../../tests/envelope.cpp) 复核各退台层的窗台、窗顶、色号和宽度，再看亚像素覆盖积分、反射方向和转向过程。室外光照用 scene.sky 的局地竖直，普通材质检视保留工作室照明。读取都市地表的水面权重时不要把玻璃标记当作水深。

步行用 [home.frag](../../../shaders/material/home.frag) 和 [walk_tone](../../../shaders/postprocess/walk_tone.frag)。不透明全覆盖路径保留早期深度剔除，`home_transition.frag` 通过同源宏编译供渐隐和玻璃使用。按[管线选择](../../../engine/rhi/vulkan/scene_pipeline.hpp)同时检查冷启动、懒加载和重建。对比整帧与门洞局部，包括玻璃随动、受光面、斜视木纹、奇数尺寸 HUD 和猫眼采样边界。

发生玻璃亮点时，在 [walk_coverage.glsl](../../../shaders/common/walk_coverage.glsl) 查 HDR alpha 的精确定义。当前 ABI 9 把全覆盖不透明值与透过玻璃后的值分开，源透明度仍供固定功能混合。两种表示按各自深度计算雾。要同时看实墙、天空、玻璃后另一栋楼和不透明前景。修改标记时同步所有生产者、后处理与 [着色器缓存版本](../../../tools/shader_build.py)。

检查[镶板门](../../../game/runtime/home_door.cpp)时，日间正视可见槽内的掠射反光，夜间低位横档还需检查门灯。固定机位分别核对正背面、外沿和槽内。区分阴影、直接光与天空反射。横板的 V 槽还要和[同机位面积平均参考](../../../tests/home_graphics.py)比较，保留日间与黄昏两组证据。用全局降低光泽来掩盖沟槽里的亮线会误伤五金和漆面。

## 工作流程和实现指导

1. 从 [顶点](../../../shaders/material/mesh.vert)、[片元](../../../shaders/material/mesh.frag) 与 [管线](../../../engine/rhi/vulkan/scene_pipeline.hpp) 核对 location、set、binding、Vulkan format、矩阵布局、结构偏移和阶段可见性。C++ 对应缓冲用明确步幅、对齐和偏移断言；SPIR-V 通过结构验证后仍要验证接口与宿主数据一致。
2. 标记每项数据所在空间、长度单位及编码。相机相对坐标先在 CPU 侧使用双精度减原点，随后转 float。验证投影后的深度范围、阴影投影除法和越界逻辑；非均匀缩放的法线按逆转置变换。基础色按 sRGB 输入时用正确的纹理格式解码；粗糙度、金属度和深度保持线性数据。光照和 PBR 计算在线性空间，留一个输出显示转换点。
3. 用固定输入拆分可观察输出。取先后可切换的法线、粗糙度、阴影可见度或线性辐亮度仅用于定位。对归一化零向量、零粗糙度、掠射角、除零与 NaN 定义有限处理。调整阴影 bias 时同时检查自阴影条纹、阴影脱离和边缘覆盖。
4. 用参考材质和真实地表、楼体分别对照。[PCF](../../../shaders/shadow/filter.glsl) 半径 1 时用四次 `textureGather` 覆盖滑动的 3×3 窗口，先比较深度，再按子像素覆盖面积加权。核对四个分量的排列、白色边界和半径 0 的单采样变体。固定镜头、统一预热帧数，记录分通道 GPU 时间和相同位置的明暗差，检查慢速移动时的阴影跳动。
5. 引入复杂效果前用一个最小通道打通 shader→pipeline→实际呈现路径。为命令和捕获证据记录设备、驱动、窗口后端和固定视角；资源预算记录在相关质量报告。

## 质量检查和验收

- 构建并运行图形回归，检查 SPIR-V 验证、Vulkan 验证与离屏回读。装有验证层时，运行 `./build/debug/omg_runtime --headless --validation --frames 6 --capture build/debug/shader-check.ppm`。先确认正常构建完成。
- 保留阴影开关或材质变更的基线截图，目视检查正确性，再用像素差异定位回归。变化涉及数值边界时以极端材质数据和输入角度另设场景。
- 常见错误包括把线性数据当 sRGB、误用 GLSL 与 CPU 的布局、把法线作为位置变换、交换链再次输出 gamma 编码，以及用平均图片差异掩盖局部严重缺陷。

## 参考资料

- [OMG 渲染与图形回归](../../../docs/RENDERING.md)。
- [Awesome Gamedev 的跨引擎着色器检查](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/shader-programming/SKILL.md)。
- [Filament 的基于物理的材质数学](https://github.com/google/filament/blob/57d1760b7e6ec403304fa27baccdbd26be5f12a8/docs_src/src_markdeep/Filament.md.html)。
