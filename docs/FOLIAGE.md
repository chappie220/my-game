# Planet 自然生态与地表材质 · Phase 1–2

## 范围

星球地表、低空与统一街区外部共用 [Foliage](../game/runtime/foliage.cpp)。输入是已经发布的地形租约、星球定义、气候群落和城市预留区。新机位均为同一颗星球的坐标。没有添加独立地图，也没有更改旧关卡的入口。

## 离线资产

[材质清单](../assets/textures/polyhaven/PROVENANCE.md)列出 32 组 Poly Haven CC0 资产（含 12 组[城市材质](PLANET_CITY.md)）、作者和像素尺寸。[输入锁](../assets/textures/polyhaven/sources.json)记录原图 SHA-256，[输出清单](../assets/textures/polyhaven/SHA256SUMS)覆盖 96 张 PNG、来源说明和输入锁。模型为 [Rock 07](../assets/nature/rock_07.md)，原扫描网格 14,844 面，沿外壳重采样成 528 / 144 面，使用干燥巨石材质。原模型内凹遮蔽处只保留外层。其余原型由 OMG 构造，针叶、阔叶、灌木、蕨和草卡取自五套真实植物模型图集。

首次准备需要 Python 3.13、Pillow 11.3.0、NumPy 2.3.2。运行游戏及离线校验不要求安装这两个 Python 包。仅烘焙工具从[官方 API](https://polyhaven.com/our-api)请求下载清单。默认缓存分别在 build/polyhaven 和 build/rock_07。完整重烘会更新仓库内的产物。

```sh
python tools/fetch_polyhaven_assets.py
python tools/bake_rock.py
python tools/fetch_polyhaven_assets.py --offline
python tools/bake_rock.py --offline
python tools/fetch_polyhaven_assets.py --verify
python tools/bake_rock.py --verify
```

同一缓存两次烘焙的材质清单 SHA-256 均为 `673ca030a24b8b1ea5c9b642186c44a99a7417bf49982da522856bac0fb3c953`。CMake 将贴图目录指向本地源码树，启动时无网络依赖。构建产物单独迁移时也需要这个资源目录。校验工具比对哈希，运行时 libpng 读取时检查 CRC、尺寸、RGBA8、非交错和颜色空间。错误显式中断加载。

- 颜色为 sRGB，透明度保留卡片轮廓。法线和 ORM 为线性数据，gAMA 为 100000。ORM 依次存环境遮蔽、粗糙度、零金属度。
- OMG 的 V 沿图像行号增加。烘焙把三张图一起上下翻行，让原 OpenGL +Y 对应网格的 +V。旋转枝叶卡片同步旋转法线 XY。材质图集镜像采样也变换切线方向。独立高度图抽查松皮、干石、草地、海沙，法线 Y 与沿 V 的负高度差相关系数依次为 0.505、0.891、0.636、0.878。
- [地表图集](../game/runtime/surface_maps.cpp)按草地、林下落叶、干沙、碎石、干壤、层岩、雪、湿沙排成 2×4，沿用三张纹理绑定。L15 及更细地形在行星米制坐标中采样，细节从 72 m 到 192 m 淡出。保留街道铺装用的独立 meadow 材质。

## 生成与接地

1. [生成器](../engine/environment/diffusion_nature.cpp)把地球尺度的 L19 单元分成 4×4 抖动候选，每处最多再派生两个林下或碎石候选。种子、面、整数地址和语义通道决定随机数。球面域扭曲和三频噪声控制林缘。Slot-DiT 每个推理档生成一次林下偏移和尺度模板。针叶、阔叶、灌木、蕨、巨石、倒木、小岩石和草丛各有 6 种形态、两档 LOD，共 96 张网格。
2. 在本块与周围 8 块重新求候选，跨面沿拓扑邻接折叠，在立方体角点只计实际存在的邻块。按稳定优先级比较球面弦距，先裁决主层再处理小尺度候选。树干硬半径与树冠间距分开，树冠允许自然交叠。跨块枝簇按最终方向定位唯一所有者。候选在生境拒绝前竞争，因此密度会比逐个贪心补位低。
3. 定根使用同一种子、轨道和网格分辨率演化到首个完整生态日的温湿场与群落。四种温度带和 11 项群系权重影响冠形、密度、阔叶比例与雪线。实时生物量、物候、死亡、风和季节着色继续使用当前世界。天气变化不会每小时重掷树的位置。
4. 逐点检查地质、坡度、局部曲率、汇水切割、冰雪和水柱。径向射线命中当前缝合碰撞三角形。保留双精度接触点，显示时另减埋深。树木沿径向微倾，按根半径乘坡度正切再加 4.5 cm 入土。岩块按坡角正弦埋入标称高度的 25% 至 45%。倒木沿近似等高线放置，校验两端，接触偏差超过 4 cm 乘实例缩放、地形缺失或斜率过大就拒绝。
5. [地被](../game/runtime/ground_cover.cpp)在 L19 缝合三角形上按面积取重心样本。草簇密度与高度受土壤、湿度、坡度、实际邻树遮阴和裸地影响，盐生草单独限高程。不要求父块已有灌木。细草使用锥形叶片和扫描卡片。草层在完整近邻就绪后生成，缓存区分未生成与空结果，并记录含对角混合 LOD 的地形校验值。拼接拓扑变化时边缘草簇会重新取样。
6. 按根部实际视距和独立优先级连续降低冠层保留率，大冠幅更易保留。计算预算分档只决定需预生成的候选上限。树木最远 1200 m，岩石和倒木 78 m，灌木和蕨 36 m，草层 16–31 m 逐步压低。几何切换距离分别为 34、16、16、11 m。可见斑块排序后按原型、LOD、物候、色调与视锥结果组批。城市 reserves 按实例占地半径避让。

## Phase 1 Windows 实测

代码候选 `0fb39e2`，MSVC Release、NVIDIA GeForce GTX 1050 Ti 4004 MiB、驱动 560.94，DX12 离屏。回归命令如下。

```sh
cmake --preset dx12
cmake --build --preset dx12
cmake --build build/dx12 --target omg_planet_nature_tests omg_diffusion_nature_tests
ctest --test-dir build/dx12 -j3 --no-tests=error --output-on-failure -R 'PlanetNature|diffusion.nature|PlanetCharacter|Character|Physics|Interior|PlanetTerrain|PlanetStreaming|^xiangzhou\.(character|profile)$|^gltf_character$'
ctest --preset dx12
```

- 独立回归 235/235，含原有 225 项、diffusion.nature 和新增 9 项。DX12 预设 19/19。DX12 与 Vulkan 构建目录各 20 个模块均通过 Vulkan 1.3 spirv-val 和清单摘要校验。日志在 build/ph-final-qa.log、build/ph-final-metrics.log、build/ph-dx.log 和 build/anim-spirv.log。
- 74821 种子、温和气候夹具，L19 面 4 从 (189049,384096) 起 32×32 块，两边首尾中心弦长约 556×581 m。21,762 个实例含树 5,544、矿物 2,566、倒木 768。六种变体各有 3739、3489、4336、3482、4060、2656 个实例。硬半径重叠、水下陆生植物、裸岩及冰面乔木违规均为 0。两档几何根部、石底和倒木端面共 19,289 个测区内接地探针未见悬空。另测 32 对跨面邻块共 450 个实例，硬半径重叠为 0。
- 200–800 m 内 1,723 株保留树覆盖原 8×8 全部 64 个余数位置。9 个未传入母株的近景块各超过 120 丛草。正序、逆序、不同工作线程数、105 m 外接近和次小时重建得到相同实例矩阵。此处确定性限于同一构建、相同有效地形与生成输入。

### 同机位回读与帧时

改造前使用 `96b87bd` 加相机坐标，保留当时的可执行文件和着色器。改造后用 `0fb39e2`。两轮分别按前→后、后→前测量，每轮 120 个 run 帧，去掉前 20 帧后每机位每版本合计 200 帧。下表为中位数 / p95，单位 ms，采样时关闭验证与回读。原始数据在 build/planet-gen-p1-captures 下的 before-time、after-time、before-repeat、after-repeat 及 timings.csv。

| 机位 | 整帧前 | 整帧后 | GPU 前 | GPU 后 | 可见树前→后 |
|---|---:|---:|---:|---:|---:|
| hill | 19.57 / 21.08 | 21.86 / 23.01 | 18.65 / 19.81 | 20.55 / 21.31 | 320→313 |
| forest | 32.61 / 34.37 | 28.63 / 30.43 | 31.44 / 33.15 | 26.83 / 27.91 | 541→961 |
| coast | 9.74 / 10.53 | 10.70 / 13.34 | 9.14 / 9.80 | 9.93 / 10.52 | 0→0 |
| closeup_bark_rock | 26.79 / 28.01 | 27.59 / 28.67 | 25.69 / 26.60 | 26.29 / 27.06 | 76→35 |
| ridge_overview | 21.93 / 24.57 | 23.68 / 25.62 | 20.99 / 23.06 | 22.52 / 24.10 | 434→926 |

森林整帧 p95 降低 3.94 ms，其余四处提高 0.66–2.81 ms。各机位首个 run 帧仍含等待地形任务和上传等开销，改造后约 1.57–4.99 s。完整自然与地表材质库的 27 张 1024² 和 21 张 512² RGBA8 贴图合计 129 MiB，加完整 mip 链约 172 MiB，原库约 120 MiB，净增约 52 MiB。按唯一纹理像素数核算，地表四张拼为一张大图后不重复计费。实际按可见材质上传，此数不含资源对齐、驱动、暂存和其他场景资源。

```sh
build/dx12/omg_runtime.exe --planet --planet-play --terrain-only --headless --size 1120x720 --weather clear --weather-speed 0 --hour 13.5 --site hill --frames 120 --planet-stats build/hill.csv
build/dx12/omg_runtime.exe --planet --planet-play --terrain-only --headless --size 1120x720 --weather clear --weather-speed 0 --hour 13.5 --site hill --frames 2 --validation --capture build/hill.png
```

截图在 build/planet-gen-p1-captures 的 before 和 after 目录，均已逐张查看。默认种子 74821，地表开启，关闭城市层。替换上述 site 即可复现，coast 使用 shoreline。forest 采用 `--frames 24 --capture-sequence <新目录>` 的 00023.ppm 无损转 PNG，避免首帧控制器尚在接地。特写旧版用同坐标检查点。额外倒木图用 closeup_bark_rock 的同一俯角，检查点方向为 (-0.098417428572144708, -0.089566418547506244, 0.9911063850171784)，离地 2.05 m，朝向 0.16733647471676624 rad。

| 图片 | 目视观察 |
|---|---|
| hill.png | 远坡的对角树列消散，近处冠形、石堆与空地交替。坡面仍能看到原始地质分层。 |
| forest.png | 玩家站稳，草叶、蕨与枯立木交错，未见整块矩形草皮截断。中远景细枝存在像素级锯齿。 |
| coast.png | 岸边从草色变为砂砾和圆石，未见水下长草。浅水边沿仍能看出原水面三角形的折线。 |
| closeup_bark_rock.png | 可辨树皮裂纹、苔斑和石缝，根部和石底接地。未见整面高光发油或凹凸反向。 |
| ridge_overview.png | 118 m 高处俯看，原有规则树岛消失，林缘仍有疏密差。 |
| fallen_log.png | 断枝、腐木表皮及两端入土可辨，树身自然弯曲，未见两端浮空。 |

六个回读日志均启用 DX12 调试层，未见验证错误。仍有原有的 ClearRenderTargetView 优化清除值不匹配性能提示。本轮没有验证 Vulkan 实机、Linux、桌面窗口呈现或跨编译器位级一致性。布点验收覆盖空间半径和地形接地，未添加逐株角色碰撞、采伐历史或 LOD 交叉淡化。

## Phase 2 地表与水岸

### 传递和采样

- [地形生成](../engine/terrain/surface.cpp)在 Planet 飞行和可玩水文两条路径复用同一份地质采样。L15 起将 17×17 气候网格索引和八个地质分量放进两个可由 float 精确表达的 24 位整数。每个整数从低到高依次用 5 位存网格坐标，5、5、5、4 位存三个常规权重和一个冰雪权重。两组分别为岩石、泥土、沙、冰和碎石、植被、切蚀、雪。顶点阶段先解包再插值。普通 CPU 地形采样保持原始 UV，飞行和水文瓦片各有缓存命名空间。
- [地表着色器](../shaders/material/planet_ground.glsl)使用两列四行 1024² 图块，三个纹理槽和原来的瓦片绘制批次不变。地表独占的 ORM.A 存放实测位移的百分位归一化结果。片元先按坡度、法线变化、气候和地质计算各层占比，再用相对高度指数加权并归一化。八层不能解释为同一绝对海拔下的真实位移，不影响几何和碰撞。
- 每个 2 m 网格三角形混合三组带随机旋转和偏移的扫描样本。岩层限制旋转幅度。采样中心按 mip 足迹向图块内收，法线经镜像修正、逆旋转、三平面重投影后叠加到几何法线。约 1.85 m 的近景材质、16 m 斑块和 128 m 宏观变化使用行星固定坐标。近景淡出时沿用远景底色和几何法线。
- 海面几何仍在水位上，光学高程携带最低至 −256 m 的带符号海床，片元以米制高程和连续扰动计算岸线。湿沙在 0.30–1.80 m 区间退到干沙。浅水通过水深透射率混合沙底和水色，加上法线波动和碎沫。同一不透明绘制内完成，不能透视任意水下物体，没有屏幕空间折射。河湖的独立水面权重在插值前分离，低海拔河口同样保留。潜水时沿用缝合碰撞床，关闭水面遮罩。
- 两个着陆箱用实际插值中心和各自半对角线加 0.65 m 生成避让圆，与城市预留区同传。推箱时避让范围随箱移动，边缘植被可能随之显隐。暗石原型增加非对称切顶、断裂和层缝，按每个 LOD 实际三角面生成法线。扫描 Rock 07 保留。起跳与下落的离线关键帧见[角色动画](CHARACTER_ANIMATION.md)。

### Phase 2 实机验收

Windows x64 MSVC Release，GTX 1050 Ti，驱动 560.94。DX12 离屏 1120×720，种子 74821，晴天，天气速率 0。基线为 c2d4445 保留的可执行文件和着色器。对比 PNG 在 `build/planet-gen-p2-captures/{before,after}/`。跳跃改前画面在替换 GLB 前采集。帧时测量以两个版本的渲染开销为比较对象，运行时读取同一工作区，基线计时已经读入第一版收臂 GLB，不能据此推断动画单项加速。

```sh
build/dx12/omg_runtime.exe --planet --planet-play --terrain-only --headless --size 1120x720 --weather clear --weather-speed 0 --hour 13.5 --site shoreline --frames 2 --validation --capture build/coast.png
build/dx12/omg_runtime.exe --planet --planet-play --terrain-only --headless --size 1120x720 --weather clear --weather-speed 0 --hour 13.5 --site forest --frames 24 --validation --capture-sequence build/forest-frames
build/dx12/omg_runtime.exe --planet --planet-play --terrain-only --headless --size 1120x720 --weather clear --weather-speed 0 --hour 15.2 --surface-replay jump --frames 1 --validation --capture build/jump.png
```

地形用 hill、shoreline、canyon_cliff、ridge_overview，森林取 00023.ppm 无损转 PNG。峡谷基线使用原 canyon 入口加检查点，坐标 (−0.232343134709533, −0.084065219742291, 0.968994172625939)，离地 5 m，朝向 0.635323263962 rad，俯角偏移 0。跳跃与潜水用 jump、dive 回放。计时去掉验证与回读，改用 `--frames 120 --planet-stats <文件>`，各两轮，取每轮最后 100 个 run 帧合计 200 帧，排序后第 190 项为 p95。原始 CSV 在 before-time、before-repeat、after-time、after-repeat，汇总在 timings.csv。

| 机位 | 整帧 p95 前 → 后，ms | GPU p95 前 → 后，ms | 逐图检查 |
|---|---:|---:|---|
| jump | 32.35 → 47.58 | 29.58 → 33.67 | 右肘屈起，双腿前后错开。连拍中顶点到落地没有重新摊开双臂。 |
| coast | 11.82 → 16.28 | 10.70 → 15.50 | 旧的等距折线消失，近岸可辨沙底、深色湿沙、浅青水面和断续白沫。远海仍有明亮的天空反射。 |
| hill | 23.53 → 24.63 | 22.01 → 22.79 | 近坡可见土色、碎石斑块、棱角和斜切石顶。远坡整体偏淡。 |
| canyon_cliff | 20.15 → 24.17 | 19.53 → 21.56 | 崖壁大面积纵向拉丝变成横切岩层与断口。 |
| ridge_overview | 24.93 → 30.87 | 23.35 → 24.14 | 118 m 俯视未见规则纹理网格和方形明暗接缝，远树有细碎像素边缘。 |
| forest | 30.83 → 42.52 | 28.82 → 33.01 | 两箱前后的暗石清空，橙箱可见两侧没有岩石穿入，人物挡住箱体中段。 |
| dive | 29.94 → 48.02 | 12.56 → 16.84 | 相机水深 0.549 m，海床与角色投影可辨，未见水面切穿躯干或场景破面。 |

地表的三张 RGBA8 图集由 2048² 扩至 2048×4096。基础载荷从 48 增至 96 MiB，完整 mip 链约从 64 增至 128 MiB，净增约 64 MiB。高度复用 alpha。按唯一像素载荷计算，不含显存对齐、临时上传和驱动开销。

七处 GPU p95 增加 0.78–4.80 ms。整帧存在额外长尾，跳跃两轮整帧 p95 分别为 55.93 和 36.18 ms，森林 35.43 和 49.84 ms，潜水 53.06 和 32.74 ms。未确定额外长尾的单一原因。首个 run 帧约 2.11–9.85 s，未计入稳态。对照截图不覆盖所有纬度或天气。

验证对象 `5654077`。Windows Release 乱序 239/239，DX12 预设 19/19，两个后端各 20 个 SPIR-V 均通过 spirv-val 和清单散列核对，DX12 另生成 21 个 DXIL。八张高度图逐行对照图集，X、Y 法线与高度负梯度方向一致。地形测试逐点核对气候格、地质基质和海床符号。跳跃 GLB 校验与动作序列见[角色动画](CHARACTER_ANIMATION.md)。DX12 截图调试层未报验证错误，仍有既有清除值性能提示。Windows Vulkan 1.3.280 启用核心与同步验证，shoreline 实机回读 3 帧，未见验证错误，见 `build/planet-gen-p2-captures/vulkan/coast.png`。本轮未测 Linux、交互窗口或硬件显存分配峰值，低海拔河口由代码复审核对，未单独回读。
