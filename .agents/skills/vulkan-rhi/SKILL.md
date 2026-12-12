---
name: vulkan-rhi
description: "实现和排查 OMG Vulkan 1.3 后端的设备能力、命令与同步、缓冲图像、描述符、交换链、上传回读和资源回收。"
---

# Vulkan RHI

## 适用范围与约束

用于 Vk 对象的生命周期及 CPU、GPU、呈现系统之间的同步。通道逻辑依赖由 Render Graph 技能负责，材质方程由 Shader Engineering 负责。沿用 SDL3 窗口和 Vulkan 1.3 后端，RHI 上层通过 `Device` 与 `Frame` 交接。检测物理设备特性、队列、格式、内存与表面能力。

[读回](../../../engine/rhi/vulkan/readback.cpp) 验证缓冲的 memoryTypeBits、HOST_VISIBLE、HOST_COHERENT 和缓存属性。非一致内存读前执行适用范围的 invalidate。用同一画面比对输出和 CPU 耗时。沿 [网格驻留](../../../engine/rhi/vulkan/scene_gpu.cpp) 检查取消、驱逐和提交完成的先后关系。用 [图形测试](../../../tests/graphics.py) 验证同步、窗口重建与普通回读。单张 `--capture` 通常抓取首个就绪帧，限帧 `--planet --route settlements` 抓取最后一站，见 [跨区域运行测试](../../../tests/planet_civilization.py) 和 [回读时机](../../../game/runtime/runtime.cpp)。

## 工作流程和实现指导

1. 从 [设备提交](../../../engine/rhi/vulkan/device.cpp)、[能力选择](../../../engine/rhi/vulkan/context.cpp)、[交换链](../../../engine/rhi/vulkan/swapchain.cpp) 追踪正常帧与失败路径。当前使用动态渲染、Synchronization2 屏障和提交，一帧在途。检查设备特性链是否查询及启用 `synchronization2`。复用动态渲染的附件格式契约及公开的可呈现返回值。
2. 对每项资源记录相邻操作、读写范围、pipeline stage、access、layout、队列族及回收条件。RAW 和 WAW 需要合适的内存依赖，普通 WAR 只需执行顺序；布局转换、队列所有权移交与主机访问按各自规则建模。先以现有单队列语义证明正确，再评估异步 transfer 或 compute 的收益。
3. 区分帧槽和交换链图像。重置命令池或覆写每帧内存前证明提交完毕；以图像索引选择呈现等待信号量，等待该图像重新获取信号后可重用。CPU 等待图形提交 fence 只证明该次图形提交完成。获取失败、零尺寸和超时可提前返回；按正常路径重置 fence 时确保成功提交会再次发信号，提交失败则进入明确错误路径。
4. 主机可见但非一致内存按 `nonCoherentAtomSize` 与映射边界处理 flush 或 invalidate，回读先等 GPU 完成。记录 staging 何时可重用，分配失败后旧对象仍可继续使用或报告明确终止。交换链重建区分尺寸变化和格式变化，在释放旧呈现资源前证明呈现资源使用完毕。
5. 对可选能力记录回退、明确禁用或带原因拒绝。对独立图形和呈现队列测试队列族选择；采用独占共享模式时明确所有权转移。

## 质量检查和验收

- 运行 `cmake --preset debug -DOMG_GRAPHICS_TESTS=ON`、`cmake --build --preset debug` 和 `ctest --preset debug --no-tests=error -R '^runtime\.(mesh_residency|graphics|civilization)$'`，需要 Vulkan 1.3 设备、Python 3 及验证层。自动测试统一使用 `--headless`。确认日志有 `offscreen` 和 `Rendered`，不需要 X11 或 Wayland。
- 步行门窗或家具在同一帧集中出现时，对照 [MeshRanges](../../../engine/rhi/vulkan/mesh_ranges.hpp) 的区间、[设备本地页](../../../engine/rhi/vulkan/mesh_buffers.hpp)及 [暂存块](../../../engine/rhi/vulkan/mesh_upload.hpp) 的两个偏移。用 `omg_graph_tests --gtest_filter='MeshRanges.*'` 检查碎片回收，用 [runtime.mesh_residency](../../../tests/mesh_residency.cpp) 核对跨块上传、局部驱逐和逆序恢复。按[分配统计](../../../docs/GPU_RESOURCE_LIFECYCLE.md#步行网格的显存复用)区分网格数和分配数。
- 证据包含 Vulkan 核心与同步验证、成功帧数与设备/驱动，以及与任务对应的 resize、最小化/恢复、退出或读取场景。软件驱动、独立 GPU 和各窗口系统分别记录。无头模式复用一张由 fence 保护的颜色附件，跳过交换链。区分 SDL 注入的恢复事件和原生桌面呈现。
- 常见错误包括把提交 fence 当作呈现完成信号、忽视子资源范围、用全设备空闲掩盖每帧同步设计、即使特性查询失败也直接调用可选功能，以及只在捕获工具下复现时就认定竞态已解决。

## 参考资料

- [OMG 渲染链路](../../../docs/RENDERING.md)。
- [Khronos 同步示例](https://docs.vulkan.org/guide/latest/synchronization_examples.html)。
- [Khronos 交换链信号量复用](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html)。
