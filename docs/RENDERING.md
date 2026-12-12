# Phase 3 场景渲染

## 自动化图形测试

`omg_runtime --headless --frames 6 --validation --capture build/check.ppm` 在真实 Vulkan 设备或指定的软件驱动上运行。日志的 `offscreen 宽x高 target_bytes=…` 记录颜色附件分配，`Rendered` 记录成功帧数。交互路径继续报告 `Presented`。离屏设备筛选要求可读取、可写入的 RGBA8 sRGB 颜色附件，不要求 `VK_EXT_headless_surface` 或 `VK_KHR_swapchain`。提交时跳过获取和呈现信号量。回读前把附件从颜色写入转到传输读取布局，等待提交 fence 后读取暂存缓冲。下一次提交可丢弃上一次的颜色结果。时间戳和显存统计沿用相同的场景口径，离屏输出附件大小单独记录。

`--headless --window-check` 使用 SDL 的事件队列和真实尺寸变化，最小化、恢复、焦点和关闭事件由测试注入。它验证暂停、资源重建和退出，不覆盖桌面合成器与交换链呈现。自动测试都不需要连接桌面。历史桌面基准含呈现等待，不能和离屏墙钟耗时直接换算。

[都市圈](METROPOLITAN.md#怎样避免过界突变)增加分段索引绘制、互补覆盖的明暗两套渲染和目的地预热。新旧几何在同一个过渡区间内交接，阴影与可见面使用同一权重。玻璃和窗间墙共用楼层、开间与窗台参数，片元阶段对窗带覆盖率做积分。室外环境反射按场景的局部竖直方向取样。以下保留 Phase 3 的独立材质场景复现方法。

## 运行与复现

按 [README](../README.md) 构建。运行时无需源码或 GLSL 编译器。下面的命令保存实际 GPU 回读和图结构。

```bash
build/debug/omg_runtime --headless --validation --frames 6 --capture build/check.ppm --graph build/scene.dot
build/debug/omg_runtime --headless --validation --frames 6 --visibility-test --capture build/edge.ppm
ctest --preset debug -R runtime.graphics --output-on-failure
```

![金属度与粗糙度对照](images/phase3.png)

默认场景使用独立实体、共享网格、材质快照、方向光、点光和聚光灯。两排球和展台用于测量，不代表游戏资产。按 Tab 切换单通道 Triangle 校准路径。测试参数见 [材质](MATERIAL_SYSTEM.md)。集成测试将 PPM、命令、尺寸、设备日志、着色器清单和像素哈希写入构建目录的 captures。

## 数据与执行

1. ResourceManager 将程序化网格任务派给 TaskSystem。主线程创建场景和相机，等待共用网格就绪。CPU 网格发布前固定索引、子集和局部包围盒。
2. ReferenceScene 按实体提取世界变换。CPU 在双精度下减相机位置。相机和方向光分别用 Vulkan 深度区间测试包围盒，Render World 将一个可见实例拆为一个或多个 Draw。接收者与投影者可见集合彼此独立。
3. 设备等待上一提交，获取图像，上传变化的网格与参数。图按依赖给出 Shadow → Opaque → Tone。Opaque 同时完成深度测试和线性 HDR 光照，Tone 完成曝光与显示映射。没有独立深度预通道或天空几何。
4. 后端使用 Vulkan 动态渲染、Synchronization2、管线共享和每次绘制的推送常量。设备在图外处理最终颜色附件和可选截图。窗口路径另有交换链获取和呈现。计时与回读分别等待，CSV 的 GPU 样本属于上一完成提交。

| 主题 | 设计与证据 |
|---|---|
| 接口、能力、后续间接绘制 | [RHI](RHI_DESIGN.md) |
| 图编译、临时图像与 DOT | [Render Graph](RENDER_GRAPH_DESIGN.md) |
| 分配、在途引用和重建 | [资源生命周期](GPU_RESOURCE_LIFECYCLE.md) |
| 材质、灯光、编译和反射 | [PBR](PBR_IMPLEMENTATION.md) |
| 画外投影、滤波与限制 | [阴影](SHADOW_SYSTEM.md) |
| CPU、GPU、测量范围 | [性能](PERFORMANCE.md) |
| 集成和独立检查 | [验收记录](../.agent-team/reports/phase3.md) |

## 行星视图

--planet 复用场景图和 PBR 通道，Render World 在相机相对空间裁剪地块。透视主通道在顶点阶段将裁剪空间 z 设为近平面距离，除以 w 得到无限远反向深度，D32 清零并使用 GREATER。CPU 仍用有限远面作可见性测试。普通场景和方向光阴影保留常规深度。行星在 20 km 以下启用局部方向光阴影。太阳方向随局部基变化，只供检查地形。按眼点对 65536 米取模为表面细节提供相位，水权重调节材质，调试模式以层级着色并标出边界。当前天空为清屏色。

## Phase 5 环境输入

启用 --environment 后，EnvironmentView 按统一模拟时钟更新太阳方向，并在近地日落时衰减直射和环境照明。高度上升后退出局部衰减，保留另一半球的白昼。Scene uniform 为 1248 B，fog 包含雾色与消光参数，sky 包含当地上方向与云量。主场景 HDR 附件 alpha 为零时，Tone 由观察射线仰角、太阳方向和云量近似天顶到地平线的亮度。近地雾使用湿度、云量和高度。没有体积云或多次散射。

Shader ABI 和缓存键升级至 2，SPIR-V 构建检查 uniform 偏移、数组步长和末尾无符号四向量。Draw 推送常量 128 B，末尾四个 uint 分别存地块四角的湿润度、雪、覆盖率和秋色比例。各分量量化为 8 位，在片元阶段按 UV 插值。湿润度改变粗糙度和反照率，结合原地表水权重与积雪。植被提交复用普通网格与阴影路径。粗细边插值和区域群落可有分辨率差异。

[近地白天](images/environment-walk.png)和[夜晚](images/environment-night.png)使用同一地点和种子，模拟时间分别为 30 与 42 小时。[整体视图](images/environment-globe.png)在第 2190 小时回读。
