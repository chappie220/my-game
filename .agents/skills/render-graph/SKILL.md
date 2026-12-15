---
name: render-graph
description: 设计和验证 OMG Render Graph 的通道读写契约、资源版本、Kahn 拓扑排序、死通道剪枝、瞬态图像复用与后端同步映射。GLSL 方程请用 shader-engineering。
---

# Render Graph

## 适用与边界

- **触发条件**：新增或重排渲染通道、修改资源版本依赖、调整死通道剪枝、扩展瞬态图像生命周期复用或变更后处理/深度采样契约。
- **不适用**：单个 GLSL 材质方程交 `shader-engineering`，底层 VkDevice/交换链细节交 `vulkan-rhi`。
- **真实入口**：[Frame](../../../engine/renderer/frame.hpp)、[RenderGraph](../../../engine/renderer/render_graph.hpp)、[瞬态图像](../../../engine/rhi/vulkan/transient_images.hpp)、[场景纹理](../../../engine/rhi/vulkan/scene_textures.hpp)、[后端录制](../../../engine/rhi/vulkan/device.cpp) 与 [场景提交](../../../engine/rhi/vulkan/scene_gpu.cpp)。

## 执行流程

1. **建立通道读写与图外边界表**：列出每个通道的输入、输出、访问方式、阶段及副作用（如 `ShadowMap` 深度写 -> `Opaque` 采样、`Hdr` 颜色写 -> `Tone`/`WalkTone` 采样、`Depth` 保留 -> `WalkTone` binding 6 采样供深度感知 SSSSS 与雾效）。明确呈现、回读及历史帧导入的图外状态。
2. **维持单生产者与版本化依赖**：以显式资源版本表达覆盖写入，导入资源带初态、导出资源带终态；经生产者索引构建有向边并显式拒绝缺失输入、冲突写入与环。当前 `sort` 对完整图执行 Kahn 排序（队列处理 `O(P+E)`）。
3. **验证剪枝与瞬态资源别名**：指定输出时逆向标活输出与副作用，未指定则全保留。`schedule` 计算资源首次/末次使用并为同 `GraphImage` 寻找寿命互斥槽（最坏 `O(R²)`）。仅在尺寸、格式、内存类型、对齐、用途一致且 GPU 同步证明区间互斥时允许内存别名（CPU 拓扑区间仅构成单队列充分条件之一）。
4. **同步变体管线与后处理挂载**：带覆盖权重或 `OMG_ALPHA_CUTOUT` 剔除的几何在阴影与颜色通道各有独立管线变体，须双向核对筛选与绘制；步行视图经 `Frame::setDepthPost` 把 `Depth` 接入 `WalkTone` 并于 Tone 后合成稀疏 HUD，核对深度保留、布局转换与相邻帧复用。
5. **分离图逻辑测试与后端同步验证**：先保证现有 Triangle 与 `Shadow -> Opaque -> Tone` 回归通过，再按通道数、边数和瞬态峰值评估缓存或多线程录制（工作线程须各自持有独立命令池）；加缓存时键必须覆盖图结构与格式状态。

## 质量检查与验收

- 运行 Render Graph 单元回归与相关图形回归：
  ```bash
  ctest --preset debug --no-tests=error -R '^RenderGraph[.]'
  ```
- 扩展图能力时覆盖声明重排、分岔汇合、副作用通道、错误输入拒绝、槽位复用与导入资源（对照 [图测试](../../../tests/test_render_graph.cpp)）。
- 涉及输出/后处理/深度路径时补充窗口重建、Tone 后回读与 [步行回归](../../../tests/home_graphics.py)（含 HUD 显示与隐藏校验）及 Vulkan 同步验证日志。

## 常见错误

- 按通道名称或声明顺序硬编码执行顺序，而非依赖真实资源读写边。
- 遗漏呈现、离屏回读或历史帧导入的图外状态转换。
- 把同名逻辑资源的不同写入版本混作同一版本，或只更新颜色通道漏改阴影变体。
- 按 CPU 录制完成时间回收仍在 GPU 队列中的瞬态资源。

## 参考资料

- [OMG 渲染说明](../../../docs/RENDERING.md)
- [Filament FrameGraph 编译、标活和资源寿命实现](https://github.com/google/filament/blob/57d1760b7e6ec403304fa27baccdbd26be5f12a8/filament/src/fg/FrameGraph.cpp)
