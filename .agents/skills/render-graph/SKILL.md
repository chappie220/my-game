---
name: render-graph
description: "设计 OMG Render Graph 的通道读写、资源版本、拓扑排序、剪枝、瞬态资源生命周期和后端同步契约。"
---

# Render Graph

## 适用范围与约束

新增通道、依赖与资源版本，或迁移图编译、缓存和瞬态资源时使用。单个 GLSL 方程和通道内部着色交给 Shader Engineering。保持 C++23 逻辑图与 Vulkan 1.3 后端分离。现有 [RenderGraph](../../../engine/renderer/render_graph.hpp) 用位掩码表达每个资源版本的单生产者，后端根据图的转换计划记录屏障。

对照 [Frame](../../../engine/renderer/frame.hpp)、[图编译](../../../engine/renderer/render_graph.hpp)、[瞬态图像](../../../engine/rhi/vulkan/transient_images.hpp) 和 [后端录制](../../../engine/rhi/vulkan/device.cpp)。区分图像资源寿命、网格租约与实际提交完成。带覆盖权重的几何在阴影和颜色通道各有管线变体，验证两处筛选与绘制。修改输出路径时覆盖窗口重建、Tone 后回读与 [图测试](../../../tests/test_render_graph.cpp)。

## 工作流程和实现指导

1. 给每个通道建立输入、输出、访问方式、阶段及副作用表。追踪 ShadowMap 的深度写入到 Opaque 的片元采样、Hdr 的颜色写入到 Tone 采样等真实依赖。说明呈现、回读或导入资源的图外边界。读历史帧资源时把上一帧版本显式导入。
2. 沿用单生产者语义。扩展时以明确资源版本表达覆盖写入；导入资源带已知初态，导出资源带所需终态。通过生产者查找索引构造有向边并拒绝缺失输入、冲突写入和循环。现有重复扫描一般化为 O(P²)，容量扩大时采用 Kahn 队列可在 O(P+E) 时间和空间编译通道依赖，P 为通道数、E 为边数，资源声明索引另计。独立通道用稳定声明顺序作为默认，同一层需要显式优先级时把语义写入契约。
3. 有真实需求时，从最终输出和外部副作用逆向标活，之后由执行序计算资源首次与末次使用。只有尺寸、内存类型、对齐和用途符合且 GPU 使用区间由同步证明互斥时才评估别名。CPU 通道拓扑区间只是单队列情况下的一部分证据；并行队列需要额外依赖证明。
4. Vulkan 后端把抽象使用记录映射到 stage、access、layout 和必要的队列族移交。基础图排序和 Vulkan 同步分别测试。多线程记录仅用于互不冲突或在提交时明确顺序的通道，工作线程各自持有所需命令池。
5. 先让现有 Triangle 与 Shadow→Opaque→Tone 回归通过，再以通道数、边数和瞬态资源峰值评估扩展收益。若加缓存，键包含图结构与影响映射的格式等状态，并验证重建触发点。

## 质量检查和验收

- `ctest --preset debug -R '^RenderGraph[.]'` 检查现有 Shadow→Opaque 次序与错误输入。新增功能覆盖导入、声明重排、分岔汇合、无用通道和带副作用通道。后端变动再跑图形回归，保留 Vulkan 同步日志并检查输出。
- 常见错误包括只按通道名称排序、漏掉呈现和回读、把同名逻辑资源当作同一版本，以及根据 CPU 记录完成时间回收在途资源。

## 参考资料

- [OMG 渲染说明](../../../docs/RENDERING.md)。
- [Filament FrameGraph 编译、标活和资源寿命实现](https://github.com/google/filament/blob/57d1760b7e6ec403304fa27baccdbd26be5f12a8/filament/src/fg/FrameGraph.cpp)。参考图分析思路，保持 OMG 自己的图与后端接口。
