# GPU 资源所有权与回收

当前同时只有一个图形提交在途。以提交 fence 为延迟回收点，无逐对象 idle 等待。

| 资源 | 创建和持有 | 最早可释放时机 |
|---|---|---|
| 顶点和索引缓冲 | SceneGpu 按不可变网格身份缓存，持有 CPU 强引用，检查索引与子集范围 | 前次 fence 已完成且本次提交不再引用。强引用防止键地址被提前复用 |
| 材质纹理和上传缓冲 | 一张 sRGB 基色图、一张线性法线图，共用 staging，转入片元只读 | 上传后的下一次 fence 释放 staging，纹理保留至场景 GPU 对象销毁 |
| uniform、描述符与采样器 | 一个集合含 1 个 UBO 和 4 个图像绑定。每帧覆盖 uniform，推送常量随命令记录 | 覆写前等 fence。改变窗口尺寸后重写绑定，录制期间不更新 |
| 临时附件 | TransientImages 按编译槽位创建图像、内存与视图。阴影与主深度为 D32，HDR 为 RGBA16F | 复用前等待上一帧。重建等 device idle，保留固定阴影，更换主深度和 HDR |
| 着色器与管线 | 模块只需存活至管线创建结束。含行星反向深度变体的管线独立于对象数 | 开发模式等 fence 后整组重建，全部成功才交换。异常时临时对象由 RAII 回收 |
| 呈现与回读 | 每个交换链图像独占呈现信号量，获取信号量随帧使用 | 图形 fence 保护命令池和回读缓冲。重新获取同一图像后复用对应信号量。重建与退出等待设备空闲 |

几何顶点和索引合并为设备本地缓冲，通过 vkCmdCopyBuffer 写入，再由 Synchronization2 从传输写同步到顶点和索引读取。uniform 和暂存缓冲使用主机可见一致内存，缺少匹配类型会报错。图像使用设备本地内存。scene_bytes 累加实际分配要求，包含缓冲对齐开销，不含交换链、回读、隐式驱动分配和管线内部存储。该值不能代替总显存驻留统计。

## 分配库决策

评估了 GPUOpen 的 [Vulkan Memory Allocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) 和 [3.3.0 版本](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/releases/tag/v3.3.0)。MIT 许可，适合 Vulkan 1.3，支持内存类型选择、子分配与统计。Phase 3 参考场景仅少量唯一网格，实例重复利用已有缓冲。本轮沿用已有独立分配，没有增加自研子分配器，也没有引入 VMA 或测量其性能。大量独立资产会受分配数量和开销限制。

流送阶段若引入 VMA，固定版本和许可，在一个后端编译单元定义 VMA_IMPLEMENTATION，Context 在设备之后创建 allocator 并指定 1.3。Buffer 与 Image 持有分配句柄，用对应销毁函数成对释放，在所有资源回收后、销毁设备之前释放 allocator。仍由 OMG 决定帧引用、布局与 fence，测量碎片、峰值和上传尾延迟后决定默认路径。

## 行星上传与回收

Frame.residentMeshes 含活动集及已提出的预上传项，遮挡或离开视锥不触发误回收。单帧在途，上一帧 fence 通过后才可覆盖暂存页、摘除旧引用和复用几何页。小地形网格使用 26 KiB 页，最多保留 512 个空闲几何页，每帧从超过 32 页的部分释放最多 8 页。大网格走独立分配。mesh_bytes 计入空闲页和几何上传池。独立分配数量仍受设备限制，扩大预算前应重测。
