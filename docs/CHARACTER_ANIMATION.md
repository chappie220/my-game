# Planet 人形动画

星球地表第三人称读取 [human.glb](../assets/character/human.glb) 和 [locomotion.glb](../assets/character/animations/locomotion.glb)。进入地表时装载一次，按 **R** 可在地表重新读取外部动作。热替换在按键帧同步完成，可能出现导入耗时。导入失败时在标准错误流报告原因并保留上一套动作。物理位姿、形态绑模、权重和常驻顶点缓冲均不因换动作而重建。

## 换动作

1. 在 Blender 中面向角色前方校对左右脚，使用右手系，导出 glTF 2.0 Binary，启用动画采样和 Y Up。保留骨架、父节点与静止 TRS。可不带网格。每个循环的起止姿态相同，左脚着地放在周期 0，右脚放在 0.5。使用原地动作，关闭根节点水平推进。爬升也由物理内核移动。
2. 单条 take 放在 `assets/character/animations/walk.glb` 等同名文件中。文件名优先，允许 take 名为 `mixamo.com`。多条 take 在 Blender Action 或 NLA 轨道中设置下表的名字，导出到该目录内任意另一个 GLB。名字忽略 ASCII 大小写、下划线和短横线。Mixamo 导出的 FBX 需先在 Blender 里转 GLB。自行确认来源授权，仓库未分发 Mixamo 素材。
3. 启动 `omg_runtime --planet --planet-play` 或在地表按 R。默认包、角色模型内嵌动作、外部替换文件依次覆盖。相同优先级重名、无可识别动作的外部文件、缺失所需动作或损坏 GLB 显式报错。替换整套库时保留所有动作。删除替换文件后按 R 恢复原片段。更换角色模型本身需要重新加载会话。

| 控制器或预览 | 片段 | 播放 |
| --- | --- | --- |
| Grounded、Wading | idle、walk、jog、sprint | 切向速率 0、1.35、3.30、6.00 m/s |
| Crouch | crouch_idle、crouch_walk | 速度同步 |
| Airborne | jump、fall | 根据局部垂直速度切换 |
| Sliding | slide | 循环 |
| Mantle、Vault | mantle、vault | 分别采样，末帧保持至动作结束 |
| Swimming | swim_idle、swim | 水面慢速与划水混合 |
| Underwater | dive | 循环 |
| 原有坐姿预览 | seated | 保留 Pose 的坐姿入口 |

### 格式与重定向边界

- [导入器](../engine/resources/gltf_character.cpp) 读取 GLB 内嵌二进制、节点树、静止 TRS 或可分解的静态矩阵、单个共享 skin 的关节和逆绑定矩阵。动画库可无 skin。支持稀疏关键帧，时间以秒计，严格递增并带 accessor 最小和最大时间。样条切线按秒给出。仅采样节点 translation、rotation 和 scale，暂不支持动画 morph 权重、外部 URI、多 skin 或需要专用解码的扩展。
- [采样](../engine/animation/clip.cpp) 保持端点。STEP 取前键，LINEAR 使用向量线性插值或最短弧四元数球面插值，CUBICSPLINE 按相邻时间差缩放切线做 Hermite，旋转结果归一化。
- [映射](../engine/animation/humanoid.cpp) 的目标皮肤沿用 OMG 13 或 45 关节顺序。原始 human 的平铺绑定中心转换成骨盆、颈头、双臂、双腿、手腕、手指的局部层级。外部源骨架允许不同排序、额外父节点和命名空间。至少需要骨盆、颈、头和两侧上臂、前臂、大腿、小腿、脚。应保留有明确长度的静止骨架。手和指骨没有通道时沿用局部绑定姿势。
- 原生名字包括 `pelvis / neck / head / l-shoulder / l-elbow / l-upper-leg / l-knee / l-ankle / l-hand`，另一侧使用 `r-`。Mixamo 支持 `mixamorig:Hips / LeftArm / LeftForeArm / LeftUpLeg / LeftLeg / LeftFoot / LeftHand` 等，Humanoid 支持 `LeftUpperArm / LeftLowerArm / LeftUpperLeg / LeftLowerLeg` 等。Humanoid 的 Shoulder 是锁骨，随父链合成。外部库保留对应的解剖侧，静止骨盆至颈确定上轴，两髋确定横轴。采样后消去源绑定旋转，按目标与源骨向修正 A/T 姿，再转回目标局部旋转。外部异构骨架使用目标骨长并按腿长比换算骨盆起伏。需要移动关节中心的非刚性动画应在原生层级制作。人形绑定要求正缩放，样条缩放的 Bézier 控制值也须保持正值，骨盆与腿部的动画仅支持等比伸缩。不同片段的接触相位、动作速度和手指抓握仍需美术校对。
- [动画图](../engine/animation/graph.cpp) 扣除平台速度后选相邻片段，共用一个归一化相位，按实际速度与混合步幅求频率，蹲起保持步相。状态转换默认 0.16 秒，从切换瞬间的混合姿态淡入，支持中途再切换。地表横移和后退时将采样的步幅转向实际移动方向，靠近补给箱时按插值盒体留出鞋尖距离。支撑区间按走、跑、冲刺从单侧半周期缩到 0.30 和 0.22 周期。
- [Foot IK](../game/character/animation.cpp) 从已混合姿态计算脚底位置，探针验证支撑后再做锁脚、骨盆高度修正和两骨链求解。摆动、未知覆盖和离地时淡出。模型按体型适配肩部间距，用形变后绑定原点求 FK 与逆绑定矩阵，最终只发布 45 个 Z 向上矩阵。原资产的长发整束刚性绑定在头部，潜水时发梢会穿过衣物。载入时将后颈以下的刚性发片平滑过渡到躯干权重，不改已绘制的多骨权重。动作、IK 和渲染都不能写入控制器位姿。

## 默认包与重建

参考动作来自 [Quaternius Universal Animation Library](https://quaternius.com/packs/universalanimationlibrary.html) 的 [KinemIQ v1.0 GLB 发布包](https://github.com/Kinemiq/free-game-animations/releases/tag/v1.0)，CC0 1.0。步行、慢跑、冲刺、蹲伏、跳跃和攀爬等参考该包的 66 骨关键帧，适配 OMG 骨长与步幅。站立、坐姿和水中片段由离线工具制作。默认素材没有真人动捕来源声明。

在仓库根目录用 Python 3.10 以上执行以下命令。首次运行下载并校验压缩包，已下载时可用 `--archive` 指定本地文件。预烘焙 GLB 随仓库交付，运行游戏不需要 Python 或网络。

```sh
python tools/bake_character_animation.py
ctest --test-dir build/dx12 -R "CharacterAnimationClip|CharacterSkinning|CharacterPresentation|PlanetCharacter" --output-on-failure
```

[打包脚本](../tools/bake_character_animation.py) 固定 ZIP 的 SHA-256。成品校验值见 [SHA256SUMS](../assets/character/SHA256SUMS)。实机画面与性能记录见[角色控制器](CHARACTER_CONTROLLER.md)。
