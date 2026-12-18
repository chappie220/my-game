# OMG-HUMAN-004 人物资产与画面复核

## 第一轮候选与分工

基线为 `6376fa70` 和工作区的三期天气改动。工具负责人分别在 `codex/human-groom`、`codex/human-fabric`、`codex/human-pose` 完成发片、表面和姿势初稿。主工作区负责集成、迭代、导入、渲染、相机和 Colab 脚本。未提交或推送。

第一轮源码清单为 `build/human-check/fifth/build/human-logs/source.sha256`，清单摘要为 `c69a23a192fc744e2f3271a695c92ee81190feb7daf35001b19269afe7e440b9`。资产摘要为 `5160863ab9f9d54ed189436237c00c54e307cb608eb34eacaf52a8f62b8bf3fa`。在根目录对上述清单、`assets/character/human.glb` 按顺序执行 `sha256sum` 并将输出管道送入 `sha256sum` 得到任务卡候选摘要。

## 第一轮验证

- 第四轮从三个固定归档重建，两次烘焙的 GLB 逐字节相同。第五轮沿用该资产，仅改动 `walk_tone.frag`。上游许可、版本和贴图通道详见[资产记录](../../assets/character/README.md)。
- 最终 Colab CPU High-RAM 使用 GCC 14.2、Ninja、Vulkan 1.3 目标与 llvmpipe。启用 `-DOMG_GRAPHICS_TESTS=ON`，完整 Release 构建和 17 个 SPIR-V 模块验证通过。GCC 对既有 `game/shop/store.cpp` 的 `furnishStore` 发出数组边界警告。没有独显或桌面交换链测试。
- `build/human-check/fifth/build/human-logs/` 的 `cpu.log`、`priority.log`、`gpu.log` 共 85 + 6 + 12 项 CTest 通过。18 项 `runtime.*` 全部执行，`validation.log` 为空。九个机位均以 `--headless --validation --play --frames 1 --size 1280x720 --ai-effort low` 回读。创建器保留 UI，其他机位使用 `--no-hud`。街景与户外肖像分别使用行星晴天当地 10 点和 9 点。
- 第二轮曾发现单次发片裁剪与光谱散射回归。保留普通裁剪与 LOD 语义，用归一化色度阻止彩色边缘串色。新测试覆盖软发片单次混合、深度遮挡和顶点透明度。行星步行启动时使用采样地表定位相机，等碰撞覆盖就绪后再跟随碰撞面，避免粗网格弦面把相机带到海平面以下。大气输入检查保持原样。
- 独立测试工程师只读核对 579 个源码摘要、103 个不同测试 ID、28 张内嵌 PNG 的格式、9 张回读与日志。独立审查员复核了人像草稿隔离、植物与发片顺序、HDR 标签，以及最后两轮资产与后处理差异。运行由主会话统一在自停脚本中完成。
- 默认人像短发无胡须时，眉、睫、头发各增加一次不写深度的混合绘制。正面回读记录 17 次绘制、5,149,064 字节网格数据。皮肤扩散复用 18 个邻域采样位置，在邻近发束时额外读取深度。未测独显稳态帧时。

## 第一轮目视结果与限制

主会话逐张查看了 `build/character-previews/` 的 01 至 09。下睑黑点、前额亮带和胡须矩形已明显减轻。长发侧面仍有平行发束，短发轮廓有少量突出的发片。近看胡须分布、眼神和衣料仍有人工感。细发混合沿绘制顺序执行，未逐三角形排序。此轮通过工程回归，保留视觉审查状态，尚未达到以假乱真的照片质量。

## 第二轮高精度人物

历史任务卡已有 OMG-HUMAN-001，本次沿用第一轮报告路径，任务卡改用 OMG-HUMAN-004。候选为 `9773f1518c1dd9d89b0f50747f7e37b0b0de61edbafbc414b9511985c07c5a29`，摘要算法与第一轮相同。源码清单位于 `build/round2/sixth/build/human-logs/source.sha256`，SHA-256 为 `c40a11189241de94d3cc8386bcc5dd814635220d1c570cd610d5f98ff387d2bd`。GLB 的 SHA-256 为 `eaae6da481a6689c1539e1d9fd3a1b49cfc5524d57c7b372b2e4a668b719de6c`。

### 实现与代价

- 贴图、解码和毛发分别从 round2-maps、round2-decode、round2-groom 的独立候选集成。主工作区负责 Vulkan 格式选择、渲染图、双附件、光照、相机及回读后的迭代。皮肤贴图保留 16 位样本，底色导入时转成线性浮点。第一轮原始底图的信息量仍受上游 8 位素材限制。
- `build/round2/third.log` 记录了三份输入校验、两次全量烘焙及逐字节比对。后续仅改渲染与测试，沿用相同 GLB。三张 2048² 贴图各有 12 级 mip，上传第零级各 64 MiB。纹素存储总计约 256 MiB，成品增至 55.54 MiB。1280×720 下两张 RGBA32F 颜色附件理论合计 28.125 MiB，比原先单张 RGBA16F 多约 21.09 MiB。正面机位 17 次绘制，网格 5,226,472 B。未测独显、桌面交换链和稳态帧率。
- [渲染说明](../../docs/RENDERING.md)记录了 ABI 17、散射边界和镜面分离。发片混合时保留峰值以识别覆盖区。皮肤扩散排除已混入毛发的中心和邻点，发根遮蔽修正独立运行。此选择保留发丝细节，但在半透明发丝下面不执行屏幕空间扩散。没有增加独立混合的设备要求。
- 影棚使用近中性的 RGB 灯光，未做实测光谱或显示器 D65 标定。眉弓、眼裂、颊面、下颌、鼻和唇的非对称来自绑定基形，唇内缘按 UV 收拢。皮沟、毛孔、雀斑和区域粗糙度写入高精度图。下睑泪膜以角膜和眼睑的相邻深度定位。

### 第二轮验收

- 最终 Colab CPU High-RAM 运行记录为 `build/round2/sixth.log`。完整 GCC 14 Release 构建通过，17/17 个 SPIR-V 经 Vulkan 1.3 目标验证。GCC 仍报告已有的 `game/shop/store.cpp:133` 数组边界警告。所有会话由带 EXIT trap 的脚本执行，结束后查询无活动会话。
- `build/round2/sixth/build/human-logs/` 中 `cpu.log` 为 402/405，`priority.log` 与 `gpu.log` 为 6/6 和 12/12，合计 420/423。天气和大气相关的 13 项 CPU 测试均通过。llvmpipe 启用核心与同步验证，`validation.log` 为空。材质管线内部 7 项均通过，包含镜面峰值、多层透明发片和光谱双边扩散。回读日志可查两张场景附件与三张皮肤纹理的 `VK_FORMAT_R32G32B32A32_SFLOAT`。最终 PNG 由 8 位 sRGB 显示输出无损转存。
- `build/round2/second/baseline.log` 用第一轮源码独立复现了三个失败。CityMorphology.FrontagesKeepFullConflictAndSightEnvelopeClear 的体量种类数为 166/222，未超过 75%。HomeSession.StreetAndExposedSoilBothReachTheHillsideDoor 和 HomeSession.CrossTheOpenDoorAndWalkAroundTheShelfToAWindow 均报告找不到可步行住宅地址。未改城市生成、住宅样本或判定阈值。
- 独立审查员指出了多层发片峰值和实际覆盖率的差异。第四次运行中新增回归在边缘检出 18 级偏差。第五次修订通过用例，但观察到额前暗边。第六次保留发根接触修正后，原 1 级容差通过，暗边消退。审查员复核最终改动，独立测试工程师核对 579 个源码摘要、资产、全部测试计数和 11 份回读。中途 SSH 断开的那次运行不计入最终验收。

### 目视结论

主会话逐张查看 `build/character-previews/` 的 01–09、10_skin_macro_closeup 和 10_weather_clear_midday。额头和鼻头的大块白斑、橙红鼻尖、前额整齐齿状边缘和横穿虹膜的亮线已显著减轻或消失。侧光短发仍有弧形高光与少量尖角，长发平行束和创建器肩颈处的片状边缘较明显。胡须可见独立纤维，口周仍有成束和细亮点。微距及户外侧颊的凹凸略重，眼神与表情仍有模型感。尚未达到照片级验收。
