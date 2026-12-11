# Phase 3 场景渲染

## 运行与复现

按 [README](../README.md) 构建。运行时无需源码或 GLSL 编译器。下面的命令保存实际 GPU 回读和图结构。

```bash
build/debug/omg_runtime --validation --frames 6 --capture build/check.ppm --graph build/scene.dot
build/debug/omg_runtime --validation --frames 6 --visibility-test --capture build/edge.ppm
ctest --preset debug -R runtime.graphics --output-on-failure
```

![金属度与粗糙度对照](images/phase3.png)

默认场景使用独立实体、共享网格、材质快照、方向光、点光和聚光灯。两排球和展台用于测量，不代表游戏资产。按 Tab 切换单通道 Triangle 校准路径。测试参数见 [材质](MATERIAL_SYSTEM.md)。集成测试将 PPM、命令、尺寸、设备日志、着色器清单和像素哈希写入构建目录的 captures。

## 数据与执行

1. ResourceManager 将程序化网格任务派给 TaskSystem。主线程创建场景和相机，等待共用网格就绪。CPU 网格发布前固定索引、子集和局部包围盒。
2. ReferenceScene 按实体提取世界变换。CPU 在双精度下减相机位置。相机和方向光分别用 Vulkan 深度区间测试包围盒，Render World 将一个可见实例拆为一个或多个 Draw。接收者与投影者可见集合彼此独立。
3. 设备等待上一提交，获取图像，上传变化的网格与参数。图按依赖给出 Shadow → Opaque → Tone。Opaque 同时完成深度测试和线性 HDR 光照，Tone 完成曝光与显示映射。没有独立深度预通道或天空几何。
4. 后端使用 Vulkan 动态渲染、Synchronization2、管线共享和每次绘制的推送常量。设备在图外处理交换链布局、可选截图和呈现。计时与回读分别等待，CSV 的 GPU 样本属于上一完成提交。

| 主题 | 设计与证据 |
|---|---|
| 接口、能力、后续间接绘制 | [RHI](RHI_DESIGN.md) |
| 图编译、临时图像与 DOT | [Render Graph](RENDER_GRAPH_DESIGN.md) |
| 分配、在途引用和重建 | [资源生命周期](GPU_RESOURCE_LIFECYCLE.md) |
| 材质、灯光、编译和反射 | [PBR](PBR_IMPLEMENTATION.md) |
| 画外投影、滤波与限制 | [阴影](SHADOW_SYSTEM.md) |
| CPU、GPU、测量范围 | [性能](PERFORMANCE.md) |
| 集成和独立检查 | [验收记录](../.agent-team/reports/phase3.md) |
