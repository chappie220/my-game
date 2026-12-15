---
name: asset-pipeline
description: 设计和验证 OMG 模型、glTF/GLB 角色、PBR 纹理与 LOD 的导入、确定性烘焙、来源摘要、异步加载与共享租约生命周期。
---

# 资产管线

## 适用与边界

- **触发条件**：离线导入器（如 glTF 2.0/GLB 与形变目标）、确定性资源烘焙、内容哈希与许可记录、CPU 纹理/网格校验及运行时共享租约与设备资源生命周期。
- **不适用**：纯 Vulkan 屏障/描述符同步交 `vulkan-rhi`，材质光照方程交 `shader-engineering`。
- **真实入口**：
  - 通用资源与租约：[ResourceManager](../../../engine/resources/resource_manager.hpp)、[Mesh](../../../engine/renderer/mesh.hpp)、[TextureImage](../../../engine/renderer/texture.hpp)、[Frame](../../../engine/renderer/frame.hpp) 与 [GPU 上传](../../../engine/rhi/vulkan/scene_gpu.cpp)。
  - 角色 GLB 导入与烘焙：[gltf_character](../../../engine/resources/gltf_character.hpp)、[角色资产烘焙脚本](../../../tools/bake_character_assets.py) 与 [资产校验和](../../../assets/character/SHA256SUMS)（支持 `--character-asset` / `custom.glb` 覆盖）。
  - 生成式建筑几何：[楼体](../../../engine/settlement/buildings.cpp) 与 [都市圈几何](../../../game/runtime/metro_geometry.cpp)（发布前须调用 `Mesh::finalize`）。

## 执行流程

1. **冻结格式支持矩阵与来源元数据**：明确 glTF 2.0 节点、primitive、稀疏 morph target、骨骼/蒙皮、材质、内嵌 PNG 纹理与扩展支持范围；记录来源、作者、许可（如 CC0）、变换、版本与 SHA-256 摘要，严格区分合法缺省值、不支持的必需扩展与损坏数据。
2. **单边界严格校验输入**：导入边界一次性检查文件长度、accessor `count/stride/offset` 溢出、索引越界、坐标与法线/切线有穷性、材质/纹理索引及 URI 越界；预分配前检查字节与对象预算。统一米制、右手坐标系、绕序与色彩编码（BaseColor/Emissive 为 sRGB，Normal/ORM 保持线性）。单遍结构校验 `O(V+I+D)`，图像解码按输入字节单计。
3. **确定性内容键与原子发布**：区分持久内容 ID 与进程内槽句柄。烘焙缓存键覆盖所有影响内容的输入、依赖摘要、转换参数、目标平台与烘焙器版本；拒绝依赖环并固定输出排序，验证通过后原子发布整包，失败保留上一有效包。
4. **异步解码与代际租约交付**：worker 解码为不可变 CPU 数据，由资源所有者线程提交 GPU 上传；同键合并请求且消费者独立持有租约。发布时核验消费者 epoch、内容版本与设备代际，晚到回调仅释放自身资源；GPU 对象保留至最后使用它的提交完成。
5. **重建配方与预算降级**：设备回收或重载时复用重建配方，明确可占位回退的可选资源与阻断加载的必需依赖；验证共享租约的取消、单方退出与末份释放顺序。

## 质量检查与验收

- 运行现网资产与纹理契约测试，并对 GLB 资产运行结构/预算校验：
  ```bash
  ctest --preset debug --no-tests=error -R '^(texture[.]contract|gltf_character|xiangzhou[.]character)$'
  ```
- 新增导入器须覆盖最小有效资产、缺失依赖、越界 accessor、坏格式与超预算夹具（参照 [gltf_character](../../../tests/gltf_character.cpp) 与 [texture_pbr_pipeline](../../../tests/texture_pbr_pipeline.cpp)）；同输入重复烘焙及乱序并发烘焙须产出一致摘要。
- 验证双消费者共享纹理（任一取消后另一方正常绘制）、加载中途退出/切设备的晚到隔离，以及固定相机下的尺度、色彩、法线与 LOD 接缝目视检查。

## 常见错误

- 仅以绝对路径或文件 `mtime` 作为烘焙缓存键，破坏跨机确定性。
- 异步回调持有过期场景/实体裸指针，或忽略设备代际覆盖新会话状态。
- 仅在 GPU 正常帧验证共享资产，漏测一方取消、设备重置与内存驱逐路径。
- 在导入器下游静默钳制损坏几何或跳过必需扩展，掩盖源资产错误。

## 参考资料

- [Khronos glTF 2.0 规范](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html)
- [glTF Validator 的结构和坏输入测试](https://github.com/KhronosGroup/glTF-Validator/blob/40a561dad1bfaee4f1adbcb3d0fb0718fdf6b200/test/base/base_test.dart)
- [Awesome Gamedev 的 3D 资产流程](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/create-game-assets/references/three-d-pipeline.md)
- [Open Game Skills 的资产租约和恢复分析](https://github.com/jammyfu/open-game-skills/blob/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/asset-runtime/reference/recovery-protocol.md)
