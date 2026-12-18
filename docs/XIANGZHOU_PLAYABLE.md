# 香洲早期可玩切片

```sh
cmake --preset release
cmake --build --preset release
./build/release/omg_runtime --settlement study-xiangzhou --play --home-state build/xiangzhou.home
```

仅 `--play` 启动新街区。无 `--play` 的香洲勘测与图集，以及显式指定地址或旧住宅的导览，保持原入口。街区以同一程序化勘测选出的沿海道路中心线为基准，局部场地整平，外围与勘测高程平滑衔接。建筑内部重用既有两级模型、权重与街区流式调度，不是对真实街道逐栋复刻。

| 按键 | 操作 |
|---|---|
| WASD / Shift | 行走 / 快走；上车后为油门、刹车或倒车、转向 |
| 方向键 / 按住左键拖动 | 转动视角 |
| E / F / 右键 | 使用门、任务物件或车辆 / 反锁 / 猫眼 |
| Space / V | 手刹 / 切换视角 |
| C | 角色定制，可单独以 `--character-creator` 进入 |
| Tab / `[` `]`、V（定制界面） | 切换 4 类参数页（脸型/五官/毛发肤色/体型穿搭）/ 切换机位（面部特写/半身/全身） |
| W/S、A/D、方向键/拖拽、滚轮（定制界面） | 选参数、改数值、左右旋转与上下平移、滚轮缩放 |
| R / Backspace / Enter（定制界面） | 随机 / 重置 / 确认保存 |
| J / H | 切换任务 / 显示键位 |

角色外貌（24 项，含女性至男性形态和成年年龄）、步行视角与三条任务进度写入独立、带校验的香洲存档（`OMG-XIANGZHOU-3`，使用 `--home-state` 指定）。读取第 2 版时先校验原始内容，新增两项初值为零，下次保存写入第 3 版。第 1 版与旧勘测存档仍不兼容。当前复活点固定在街边，不保存车辆和角色位置。临街车辆只可在本切片的现有道路范围内行驶。

可选 `--ai-effort low|medium|high|very_high|ultra`；默认 `high`。不使用另训权重。

离屏回读示例：

```sh
./build/release/omg_runtime --settlement study-xiangzhou --play \
  --headless --validation --xiangzhou-view quest --capture build/xiangzhou-quest.ppm
```

机位还可选 `creator`、`street`、`drive`、`aerial`。`audit` 是显式测试回放而非玩家模式。不把软件 Vulkan 的耗时当作独显帧率。

## 人物资产接入

运行时按命令行 `--character-asset /path/to/model.glb`、`assets/character/custom.glb`、`assets/character/human.glb` 的优先级选择一个文件。显式指定的路径相对于进程工作目录，内置路径由 CMake 绑定源码资产目录。每次启动香洲会话解码一次，替换文件后需重新启动。错误会终止加载。构建和游玩都不需要 Python 美术工具。重建文件需要另装[离线烘焙依赖](../assets/character/README.md)。

[导入器](../engine/resources/gltf_character.hpp)支持以下 glTF 2.0 子集。可用单个未蒙皮网格替换外观。要编辑面部或在行走时弯曲关节，替换资产须提供相应的命名形变和蒙皮。

- 使用米制、右手系、Y 向上、正 Z 朝前。先烘焙网格节点变换。单个 GLB 含 JSON、BIN，一个内嵌缓冲区。所有 mesh 各读取一次，只支持 TRIANGLES。文件限 128 MiB，JSON 限 4 MiB，累计解码数据预算 384 MiB，最多 256 个 primitive，PNG 最大边 4096。外部 URI、必需扩展、压缩网格、动画片段、任意层级骨架和透明混合均不属于角色驱动接口。
- `POSITION` 为必需的 float VEC3，纹理要求 `TEXCOORD_0`。支持 `NORMAL`、`TANGENT`、`COLOR_0` 和可选索引。形变的 `POSITION` 和可选 `NORMAL` 是 float VEC3 位移，支持稀疏 accessor。每个 mesh 的 `extras.targetNames` 按 targets 顺序排列。未知控制保持零权重。CPU 在绑定空间叠加形变，再按权重蒙皮。蒙皮后按面积累积顶点法线，跨 UV 分割点平滑，按 UV 图表重建正交切线。
- 材质使用 metallic-roughness，基色为 sRGB，法线、ORM 为线性。内嵌 PNG 按 UV 边缘钳制。16 位图解码到 RGBA32F。ORM+SSS 共图时应将同一纹理同时绑定到 `occlusionTexture` 和 `metallicRoughnessTexture`。分图时尺寸须一致。透明发片使用 `MASK` 和正的 `alphaCutoff`。毛发标签 6 支持以顶点 alpha 调节遮罩。
- 可选材质 `extras.surfaceTag` 为 4 皮肤、5 眼、6 毛发、7 布料、8 皮革。材质 `extras.group` 选择 `skin`、`eyes`、`eye_occlusion`、`tearline`、`brows`、`lashes`、`top`、`trousers`、`shoes`、`hair0` 至 `hair5`、`beard1` 至 `beard3`。无须时不提交胡须。未分组网格始终可见。眼色调节依赖 MakeHuman 双眼图集的虹膜位置。标签 5 的遮蔽壳以 `COLOR_0.r` 给出透光率。泪线和遮蔽壳随眼球一起接收眼色和形变。
- 内置人物采用 45 个平移关节，共用一个单位变换父节点。前 13 个依次为 pelvis、neck、head，左侧和右侧各按 shoulder、elbow、upper-leg、knee、ankle 排列。接着为左手、右手，各有手腕和拇指至小指每指三节，从近端向远端排列。腕部索引为 13、29。旧的 13 关节自定义人物保留原姿态。每顶点一组 `JOINTS_0`、`WEIGHTS_0`。可选 `skins[0].extras.jointMorphs` 按形变名映射到同序的关节平移增量数组。站姿从 hm08 A 姿态放下双臂，步态与行走距离同步，驾车时按座椅姿态调整。根据形变后的掌面计算屈曲轴，腕部角度和各指弯曲程度随步态及坐姿改变。布料、发丝与手部均未做实时接触求解。

用以下命令检查固定机位。脚本使用 Pillow 将原始 PPM 无损转成 PNG，输出在 `/tmp`。除街景外，机位使用固定的预览草稿，适合对比不同烘焙结果。

```sh
python3 tools/capture_character.py build/release/omg_runtime
build/release/omg_runtime --settlement study-xiangzhou --play --headless --frames 1 \
  --validation --no-hud --size 1280x720 --xiangzhou-view three-quarter \
  --character-asset assets/character/human.glb --capture build/portrait.ppm
```

脚本默认机位为 `front`、`three-quarter`、`female`、`bust`、`full` 和 `street`。影棚还可用 `creator`、`beard` 和 `skin-macro`。显示创建器时去掉 `--no-hud`。户外特写使用 `--planet --weather clear --hour 9 --xiangzhou-view sun-portrait` 替换聚落与机位参数。
