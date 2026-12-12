---
name: render-graph
description: "设计 OMG Render Graph 的通道读写、资源版本、拓扑排序、剪枝、瞬态资源生命周期和后端同步契约。"
---

# Render Graph

## 适用范围与约束

新增通道、依赖与资源版本，或迁移图编译、缓存和瞬态资源时使用。单个 GLSL 方程和通道内部着色交给 Shader Engineering。保持 C++23 逻辑图与 Vulkan 1.3 后端分离。现有 [RenderGraph](../../../engine/renderer/render_graph.hpp) 用位掩码表达每个资源版本的单生产者，后端根据图的转换计划记录屏障。

对照 [Frame](../../../engine/renderer/frame.hpp)、[图编译](../../../engine/renderer/render_graph.hpp)、[瞬态图像](../../../engine/rhi/vulkan/transient_images.hpp) 和 [后端录制](../../../engine/rhi/vulkan/device.cpp)。区分图像资源寿命、网格租约与实际提交完成。带覆盖权重的几何在阴影和颜色通道各有管线变体，验证两处筛选与绘制。修改输出路径时覆盖窗口重建、Tone 后回读与 [图测试](../../../tests/test_render_graph.cpp)。

步行视图通过 `Frame::setDepthPost` 将 Depth 加到 Tone 的输入。核对深度附件保留、布局转换、binding 6 采样与相邻帧复用。[实际场景录制](../../../engine/rhi/vulkan/scene_gpu.cpp) 在 Tone 后合成稀疏 HUD，按 [步行回归](../../../tests/home_graphics.py) 检查回读是否包含或按需隐藏提示。

## 工作流程和实现指导

1. 给每个通道建立输入、输出、访问方式、阶段及副作用表。追踪 ShadowMap 的深度写入到 Opaque 的片元采样、Hdr 的颜色写入到 Tone 采样等真实依赖。说明呈现、回读或导入资源的图外边界。读历史帧资源时把上一帧版本显式导入。
2. 沿用单生产者语义。扩展时以明确资源版本表达覆盖写入，导入资源带已知初态，导出资源带所需终态。通过生产者查找索引构造有向边并拒绝缺失输入、冲突写入和循环。当前 sort 使用入度与就绪队列对完整图执行 Kahn 排序，含将被剪枝的分支。P 个通道和 E 条依赖边的队列处理为 O(P+E)，资源索引与声明扫描另计。
3. 有指定输出时逆向标活输出和副作用，无指定输出保留全部。schedule 计算资源首次与末次使用，为瞬态资源线性查找同 GraphImage、寿命互斥的可复用槽，最坏扫描成本随资源数呈平方增长。只有尺寸、内存类型、对齐和用途符合且 GPU 使用区间由同步证明互斥时才评估别名。CPU 通道拓扑区间只是单队列情况下的一部分证据；并行队列需要额外依赖证明。
4. Vulkan 后端把抽象使用记录映射到 stage、access、layout 和必要的队列族移交。基础图排序和 Vulkan 同步分别测试。多线程记录仅用于互不冲突或在提交时明确顺序的通道，工作线程各自持有所需命令池。
5. 先让现有 Triangle 与 Shadow→Opaque→Tone 回归通过，再以通道数、边数和瞬态资源峰值评估扩展收益。若加缓存，键包含图结构与影响映射的格式等状态，并验证重建触发点。

## 质量检查和验收

- `ctest --preset debug --no-tests=error -R '^RenderGraph[.]'` 检查依赖次序、错误输入、剪枝、槽位复用与导入资源。扩展时覆盖声明重排、分岔汇合和副作用通道。后端变动再跑图形回归，保留 Vulkan 同步日志并检查输出。
- 常见错误包括只按通道名称排序、漏掉呈现和回读、把同名逻辑资源当作同一版本，以及根据 CPU 记录完成时间回收在途资源。

## 参考资料

- [OMG 渲染说明](../../../docs/RENDERING.md)。
- [Filament FrameGraph 编译、标活和资源寿命实现](https://github.com/google/filament/blob/57d1760b7e6ec403304fa27baccdbd26be5f12a8/filament/src/fg/FrameGraph.cpp)。参考图分析思路，保持 OMG 自己的图与后端接口。
