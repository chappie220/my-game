---
name: shader-engineering
description: 实现与验证 OMG GLSL/SPIR-V（ABI 12，17 模块）的管线输入、PBR 材质、人类皮肤/毛发着色、Alpha 镂空、SSSSS、AgX 色调映射与阴影采样，排查可见渲染缺陷。
---

# 着色器工程

## 适用与边界

- **触发条件**：新增或修改 GLSL 着色器、材质编码、阴影过滤、色域/色调映射与后处理，排查黑屏、亮点、阴影瑕疵或色彩失真。
- **不适用**：通道间依赖调度交 `render-graph`，Vulkan 屏障与资源生命周期交 `vulkan-rhi`。
- **真实入口（当前着色器 ABI 12，共 17 个 SPIR-V 模块）**：
  - 变体构建与反射校验：[shader_build.py](../../../tools/shader_build.py)、[Frame 与 Draw](../../../engine/renderer/frame.hpp)、[管线选择](../../../engine/rhi/vulkan/scene_pipeline.hpp)、[GPU 打包](../../../engine/rhi/vulkan/scene_gpu.cpp)。
  - 核心着色器：[mesh.vert](../../../shaders/material/mesh.vert)、[mesh.frag](../../../shaders/material/mesh.frag)（含材质标签 4–8 皮肤/毛发/眼睛/布料/唇部与 binding 7 ORM）、[home.frag](../../../shaders/material/home.frag)、[walk_tone.frag](../../../shaders/postprocess/walk_tone.frag)（深度感知 SSSSS + 雾效）、[film.glsl](../../../shaders/common/film.glsl)（AgX 色调映射）、[cutout.glsl](../../../shaders/common/cutout.glsl)（IGN alpha hashing）、[shadow_cutout.frag](../../../shaders/shadow/shadow_cutout.frag)、[coverage.glsl](../../../shaders/common/coverage.glsl)、[coverage.frag](../../../shaders/shadow/coverage.frag)、[walk_coverage.glsl](../../../shaders/common/walk_coverage.glsl) 及 [PCF](../../../shaders/shadow/filter.glsl)。

## 执行流程

1. **严守宿主与 SPIR-V ABI 契约**：同步核对 `location`、`set=0`、`binding`（0 Scene UBO、1 BaseColor、2 Shadow、3 Normal、4 HDR、5 Overlay SSBO、6 Depth、7 ORM）、push constant 偏移与阶段可见性；C++ 端保留步幅/对齐断言。修改 ABI 或变体宏（`OMG_TRANSITION`、`OMG_ALPHA_CUTOUT`）时同步更新 `shader_build.py` 的 `CONTRACT`、版本号及所有生产者/后处理。
2. **统一空间、单位与线性色彩编码**：相机相对坐标在 CPU 侧用 `double` 减原点后转 `float`；非均匀缩放法线按逆转置变换。BaseColor/Emissive 用 sRGB 解码，Normal/ORM/Depth 严守线性数据；全部 PBR 与光照在线性空间完成，仅在 `film.glsl` 输出端执行一次 AgX 显示转换。对零向量、零粗糙度、掠射角与除零保持有限数值。
3. **保护早期深度剔除与特殊编码约定**：
   - 不透明全覆盖路径禁止引入 `discard`（由 `shader_build.py` 静态拦截），透明/镂空分别走 `transition.frag` / `home_transition.frag` / `mesh_cutout.frag` / `shadow_cutout.frag`。
   - 都市圈 [建筑外壳](../../../engine/settlement/buildings.cpp) 与 `mesh.frag` 共用窗格编码（`surfaceData.y < 0` 时 `x < 0` 为实物玻璃、非负为代理墙面），读取水面权重时不得把玻璃标记误作水深；先按 [Envelope 回归](../../../tests/envelope.cpp) 复核退台窗框。
   - 步行玻璃亮点排查 [walk_coverage.glsl](../../../shaders/common/walk_coverage.glsl) 的 HDR alpha 编码（区分不透明全覆盖、透过玻璃与皮肤 `skinTag`），核对实墙、天空、玻璃后建筑与前景深度雾。
   - 覆盖权重半开区间须覆盖全域且无交集，过渡折返时两端互补；[镶板门](../../../game/runtime/home_door.cpp) V 槽须在日间与黄昏固定机位对照 [同机位面积平均参考](../../../tests/home_graphics.py)，禁止全局压低光泽掩盖槽内亮线。
4. **单通道隔离诊断与阴影验证**：通过临时可切换输出拆分法线、粗糙度、阴影可见度或线性辐亮度定位问题。阴影 `PCF` 半径 1 用四次 `textureGather` 覆盖 3×3 窗口并按子像素面积加权，同步核对半径 0 单采样、白色边界、自阴影条纹与慢移阴影跳动。
5. **先打通最小呈现路径再扩展效果**：记录设备、驱动、窗口后端、固定镜头与分通道 GPU 时间。

## 质量检查与验收

- 通过 `glslc` + `spirv-val` + `shader_build.py` ABI 反射校验，并在具备 Vulkan 验证层环境执行无头回读：
  ```bash
  ./build/debug/omg_runtime --headless --validation --frames 6 --capture build/debug/shader-check.ppm
  ```
- 保留改动前后固定机位截图，先做目视检查，再辅以局部像素差异定位；涉及极端材质参数或掠射角时补充边界测试场景，同步检查冷启动、懒加载与管线重建。

## 常见错误

- 将线性贴图（Normal/ORM/Depth）误作 sRGB 采样，或在交换链输出端重复施加 Gamma/AgX 编码。
- 未同步更新 `shader_build.py` 缓存 ABI 或遗漏阴影镂空/过渡变体导致早期深度退化或影色不一致。
- 用位置矩阵直接变换法线，或把都市圈玻璃负编码误判为水深。
- 用整帧平均像素差掩盖局部过曝、沟槽亮线、发丝噪点或皮肤溢色。

## 参考资料

- [OMG 渲染与图形回归](../../../docs/RENDERING.md)
- [Awesome Gamedev 的跨引擎着色器检查](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/shader-programming/SKILL.md)
- [Filament 的基于物理的材质数学](https://github.com/google/filament/blob/57d1760b7e6ec403304fa27baccdbd26be5f12a8/docs_src/src_markdeep/Filament.md.html)
