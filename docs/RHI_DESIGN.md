# RHI 接口与能力选择

上层只通过 `Device` 提交 `Frame`、通知 resize、请求捕获和读取统计。Scene、Frame、RenderGraph、Mesh 与 Material 不含 Vulkan 类型。GPU 对象的创建、绑定、录制与回收在 omg_rhi 中完成。窗口由调用者持有并比设备长寿。主线程串行调用。draw 返回 false 时可继续泵事件，异常会将设备置为失败态，调用者须销毁该设备。

## Vulkan 1.3

两种输出都检查图形队列、动态渲染、synchronization2、D32 采样与深度写、RGBA32F 线性采样、颜色写入与混合、双向传输和 blit、线性和 sRGB RGBA8 上传及滤波。缺少必需项会跳过设备。时间戳单独探测。

- `Presentation::Window` 还要求呈现队列、交换链扩展与 sRGB 表面。按表面能力判断能否回读。若队列族不同，交换链采用并发共享。
- `Presentation::Offscreen` 不创建表面和交换链。要求 `R8G8B8A8_SRGB` 支持颜色写入和传输读取。设备检查图像和帧缓冲尺寸上限，维护一张设备本地颜色图像。[离屏回归](RENDERING.md#自动化图形测试)无需窗口系统或无头表面扩展。

每个通道只有一个独立的动态附件集合，无子通道输入，选用 [Dynamic Rendering](https://docs.vulkan.org/samples/latest/samples/extensions/dynamic_rendering/README.html) 避免按窗口图像组合创建 framebuffer。管线创建仍须声明匹配的附件格式。

图状态映射为 stage、access、layout。以 ShadowMap 为例，早晚深度测试的附件读写转换至片元采样只读。Hdr 从颜色附件写转换至片元采样。整图以同一图形队列实现，模板见 [Khronos 同步示例](https://docs.vulkan.org/guide/latest/synchronization_examples.html)。窗口路径在颜色输出阶段等待图像获取，全部命令完成后发出呈现信号。离屏路径不提交这两个信号量。单帧在途，围栏保护附件、命令和回读缓冲的复用。

## 大规模绘制的后续设计

当前使用 CPU 提交索引绘制。设备日志逐项输出 multiDrawIndirect、drawIndirectCount、runtimeDescriptorArray、部分绑定、采样图像非一致索引和更新后绑定支持。仅查询，未启用这些特性。当前测试设备不能代表其他设备。

下一步先以 CPU 的可见 ID 列表为对照，按网格、材质和管线分组，上传相对模型矩阵与包围体到实例缓冲。计算通道产生可见索引表和间接命令。计算写后，在 DRAW_INDIRECT 阶段对命令和计数建立读取依赖，在顶点阶段对可见实例表建立存储读取依赖。支持计数时可压紧命令，否则清零隐藏项的 instanceCount。缺少多绘制时保留直接路径。仅在非一致索引、数组长度、绑定与设备上限满足时采用纹理数组，保留普通集合。参考 [Khronos 间接绘制示例](https://docs.vulkan.org/samples/latest/samples/performance/multi_draw_indirect/README.html)。

HZB 需先有可采样的深度、分级规约与上一帧遮挡失效规则。相机切换或历史失效时回退到视锥结果。Meshlet、分簇灯光和 GPU 遮挡待性能与误剔除证据支持后再进入实现。
