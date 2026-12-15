---
name: vulkan-rhi
description: 实现和排查 OMG Vulkan 1.3 后端的设备能力、命令与 Synchronization2 屏障、缓冲/纹理上传、描述符池、交换链、回读和 GPU 资源回收。通道逻辑用 render-graph，GLSL 用 shader-engineering。
---

# Vulkan RHI

## 适用与边界

- **触发条件**：Vulkan 1.3 设备特性检测、队列与命令提交、Synchronization2 屏障、PBR 纹理/网格上传与驻留、每帧描述符池、交换链生命周期及离屏回读。
- **不适用**：抽象通道拓扑依赖交 `render-graph`，着色器光照/材质方程交 `shader-engineering`。
- **真实入口**：[设备提交](../../../engine/rhi/vulkan/device.cpp)、[能力选择](../../../engine/rhi/vulkan/context.cpp)、[交换链](../../../engine/rhi/vulkan/swapchain.cpp)、[网格驻留与录制](../../../engine/rhi/vulkan/scene_gpu.cpp)、[场景纹理与 Mipmap](../../../engine/rhi/vulkan/scene_textures.hpp)、[绑定布局](../../../engine/rhi/vulkan/scene_bindings.hpp)、[CPU 纹理契约](../../../engine/renderer/texture.hpp) 及 [读回](../../../engine/rhi/vulkan/readback.cpp)。

## 执行流程

1. **追踪动态渲染与 Synchronization2 契约**：从 `context.cpp` / `device.cpp` / `swapchain.cpp` 核对物理设备特性、队列族、动态渲染附件格式、内存属性与表面能力，确认查询并启用 `synchronization2`、可选各向异性采样等特性；可选能力缺失时记录显式回退、禁用或带原因拒绝。
2. **完整建模资源同步与内存依赖**：为每项缓冲/图像记录相邻读写、pipeline stage、access、layout、子资源范围、队列族与回收条件。RAW/WAW 建内存依赖，普通 WAR 仅需执行顺序；主机可见非一致内存按 `nonCoherentAtomSize` 执行 flush/invalidate，读回前必须等 GPU 完成。
3. **严格隔离帧槽、交换链图像与描述符寿命**：
   - 重置命令池或覆写每帧缓冲/描述符池前必须证明对应提交完成；按交换链图像索引管理呈现等待信号量，等重新获取后再复用（CPU 等图形 fence 仅证明图形提交完成，不代表呈现完成）。
   - 每材质 PBR 纹理（binding 1 BaseColor sRGB、binding 3 Normal、binding 7 ORM）与 mipmap/sampler、alpha-cutout 阴影管线（`shadow_cutout`）须与 [着色器 ABI 12](../../../tools/shader_build.py) 保持绑定与池容量一致。
   - 交换链重建区分尺寸变化与格式变化，释放旧呈现资源前证明其使用完毕。
4. **验证分块显存与驻留回收**：集中加载门窗/家具/角色纹理时，核对 [MeshRanges](../../../engine/rhi/vulkan/mesh_ranges.hpp)、[设备本地页](../../../engine/rhi/vulkan/mesh_buffers.hpp) 与 [暂存块](../../../engine/rhi/vulkan/mesh_upload.hpp) 的区间偏移、取消、驱逐与提交完成先后关系，分配失败后保证旧对象可用或显式终止。
5. **保持无头可测性**：无头模式复用受 fence 保护的离屏附件跳过交换链；区分 SDL 注入恢复事件与原生桌面呈现，核对 `--capture` 抓取首个就绪帧与 `--planet --route settlements` 抓取末站的 [回读时机](../../../game/runtime/runtime.cpp)。

## 质量检查与验收

- 具备 Vulkan 1.3 设备与验证层时运行（所有自动图形测试统一 `--headless`）：
  ```bash
  cmake --preset debug -DOMG_GRAPHICS_TESTS=ON && cmake --build --preset debug
  ctest --preset debug --no-tests=error -R '^(texture\.contract|runtime\.(texture_pbr|mesh_residency|graphics|civilization))$'
  ./build/debug/omg_graph_tests --gtest_filter='MeshRanges.*'
  ```
- 核对日志含 `offscreen` 与 `Rendered` 且无 Vulkan Core/Sync Validation 报错；分别记录软件驱动、独立 GPU 与窗口后端结果。
- 涉及跨块上传与碎片回收时对照 [runtime.mesh_residency](../../../tests/mesh_residency.cpp)、[texture_pbr_pipeline](../../../tests/texture_pbr_pipeline.cpp)、[图形测试](../../../tests/graphics.py)、[跨区域运行测试](../../../tests/planet_civilization.py) 与 [显存复用统计](../../../docs/GPU_RESOURCE_LIFECYCLE.md#步行网格的显存复用)。

## 常见错误

- 把图形提交 fence 当作呈现完成信号提前复用信号量或销毁交换链资源。
- 忽略图像/缓冲子资源范围或非一致内存 `nonCoherentAtomSize` 对齐。
- 用 `vkDeviceWaitIdle` 掩盖每帧同步缺陷，或在未查询特性支持时直接启用可选能力。
- 仅因在 RenderDoc 等捕获工具下未复现就误判 GPU 竞态已修复。

## 参考资料

- [OMG 渲染链路](../../../docs/RENDERING.md)
- [Khronos 同步示例](https://docs.vulkan.org/guide/latest/synchronization_examples.html)
- [Khronos 交换链信号量复用](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html)
