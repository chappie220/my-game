---
name: asset-pipeline
description: "设计 OMG 模型、材质、纹理和 LOD 的离线导入、确定性烘焙、来源记录及异步加载、共享租约和设备资源生命周期。"
---

# 资产管线

## 适用范围与约束

适用于导入器、版本化缓存、资产校验及运行时交付。先读 [ResourceManager](../../../engine/resources/resource_manager.hpp) 的共享请求与类型约束、[Mesh](../../../engine/renderer/mesh.hpp) 的数据校验和 [Frame](../../../engine/renderer/frame.hpp) 的驻留租约。设备上传与屏障沿 [后端](../../../engine/rhi/vulkan/scene_gpu.cpp) 查证。按任务明确源格式与许可，完整导入器、骨骼求解及设备重建协议要单独验证。

生成式建筑先查 [楼体](../../../engine/settlement/buildings.cpp) 与 [都市圈几何](../../../game/runtime/metro_geometry.cpp)。比对代理和近景的米制轮廓、原点、绕序、材质和包围盒，发布前调用 `Mesh::finalize`。共享键要包含改变内容的输入。验证一方取消、另一方仍在使用和最后一份租约释放的顺序。

## 工作流程和实现指导

1. 定义输入格式支持矩阵与确定性约束。若采用 glTF 2.0，逐项确定节点、primitive、材质、纹理和扩展的支持范围。记录资产来源、作者、许可、变换、版本与内容散列。合法缺省值、暂不支持的必需扩展与损坏数据分别处理。
2. 导入前检查文件长度、accessor count/stride/offset 的溢出、索引范围、坐标有穷性、材质依赖及 URI 的解析范围。预分配前检查字节和对象预算。几何统一米制、坐标轴、绕序与法线/切线约定；基础色/自发光按其编码验证，金属度、粗糙度和法线按线性数据采样。单遍索引、顶点和依赖验证通常为 O(V+I+D)，T 字节的图像解码另计。
3. 构建资产标识与烘焙缓存键。持久内容 ID 与进程内槽句柄各有用途。结果键可使用输入及依赖内容摘要、转换设置、目标平台和烘焙器版本。遍历依赖并拒绝环，采用稳定的依赖与输出顺序。并行烘焙独立资源，成功验证后发布完整包，失败保留上一包。
4. 加载阶段由 worker 解码到不可变 CPU 结果，由资源所有者线程接受后提交 GPU 上传。同一缓存键合并读取请求，每个消费者独立持有生命周期。发布时验证消费者 epoch、内容版本及设备代际，旧回调只释放自己的资源。GPU 对象至少保留到最后使用它的提交完成。
5. 在设备回收或恢复场景中维护资源重建配方与内存预算。区分可回退占位的可选资源和阻断加载的必需依赖。场景卸载、替换和取消使用同一所有权协议，能在重复进入同一场景时稳定释放或复用缓存。

## 质量检查和验收

- 新增导入器时以最小有效资产、缺失依赖、越界 accessor、坏格式和超预算夹具验证诊断。相同版本与输入重复烘焙，以及打乱任务顺序烘焙，得到相同内容摘要。
- 两个消费者共享纹理，任一退出后另一个仍可绘制；加载途中退出或切换设备时，晚到结果不改变新会话状态。小内存压力时可观察错误或驱逐结果，循环加载时量化稳态和峰值。
- 对真实可见资产固定相机检查尺度、色彩、法线与 LOD 接缝；自动验证覆盖结构与内容预算。常见错误包括依据绝对路径或 mtime 作唯一缓存键、异步回调持有过期场景地址，以及只在 GPU 正常帧验证共享资产。

## 参考资料

- [Khronos glTF 2.0 规范](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html)。
- [glTF Validator 的结构和坏输入测试](https://github.com/KhronosGroup/glTF-Validator/blob/40a561dad1bfaee4f1adbcb3d0fb0718fdf6b200/test/base/base_test.dart)。
- [Awesome Gamedev 的 3D 资产流程](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/create-game-assets/references/three-d-pipeline.md)。
- [Open Game Skills 的资产租约和恢复分析](https://github.com/jammyfu/open-game-skills/blob/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/asset-runtime/reference/recovery-protocol.md)。
