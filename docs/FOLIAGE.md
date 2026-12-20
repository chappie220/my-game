# Planet 自然生态与地表材质 · Phase 1

## 范围

星球地表、低空与统一街区外部共用 [Foliage](../game/runtime/foliage.cpp)。输入是已经发布的地形租约、星球定义、气候群落和城市预留区。新机位均为同一颗星球的坐标。没有添加独立地图，也没有更改旧关卡的入口。

## 离线资产

[材质清单](../assets/textures/polyhaven/PROVENANCE.md)列出 16 个 Poly Haven CC0 来源、作者和像素尺寸。[输入锁](../assets/textures/polyhaven/sources.json)记录原图 SHA-256，[输出清单](../assets/textures/polyhaven/SHA256SUMS)覆盖 48 张 PNG、来源说明和输入锁。模型为 [Rock 07](../assets/nature/rock_07.md)，原扫描网格 14,844 面，沿外壳重采样成 528 / 144 面，使用干燥巨石材质。原模型内凹遮蔽处只保留外层。其余原型由 OMG 构造，针叶、阔叶、灌木、蕨和草卡取自五套真实植物模型图集。

首次准备需要 Python 3.13、Pillow 11.3.0、NumPy 2.3.2。运行游戏及离线校验不要求安装这两个 Python 包。仅烘焙工具从[官方 API](https://polyhaven.com/our-api)请求下载清单。默认缓存分别在 build/polyhaven 和 build/rock_07。完整重烘会更新仓库内的产物。

```sh
python tools/fetch_polyhaven_assets.py
python tools/bake_rock.py
python tools/fetch_polyhaven_assets.py --offline
python tools/bake_rock.py --offline
python tools/fetch_polyhaven_assets.py --verify
python tools/bake_rock.py --verify
```

同一缓存两次烘焙的材质清单 SHA-256 均为 `8b73d70f786c781426cce66dbdb27036ad464c775044e0627d2f11e8f11e0545`。CMake 将贴图目录指向本地源码树，启动时无网络依赖。构建产物单独迁移时也需要这个资源目录。校验工具比对哈希，运行时 libpng 读取时检查 CRC、尺寸、RGBA8、非交错和颜色空间。错误显式中断加载。

- 颜色为 sRGB，透明度保留卡片轮廓。法线和 ORM 为线性数据，gAMA 为 100000。ORM 依次存环境遮蔽、粗糙度、零金属度。
- OMG 的 V 沿图像行号增加。烘焙把三张图一起上下翻行，让原 OpenGL +Y 对应网格的 +V。旋转枝叶卡片同步旋转法线 XY。材质图集镜像采样也变换切线方向。独立高度图抽查松皮、干石、草地、海沙，法线 Y 与沿 V 的负高度差相关系数依次为 0.505、0.891、0.636、0.878。
- [地表图集](../game/runtime/surface_maps.cpp)按草地、林下落叶、海沙、碎石排成 2×2，沿用三张纹理绑定。L15 及更细地形在行星米制坐标中采样，按坡度、高程、底色与连续噪声混合，受积雪和水面遮罩限制。近景细节从 54 m 到 145 m 淡出。保留街道铺装用的独立 meadow 材质。

## 生成与接地

1. [生成器](../engine/environment/diffusion_nature.cpp)把地球尺度的 L19 单元分成 4×4 抖动候选，每处最多再派生两个林下或碎石候选。种子、面、整数地址和语义通道决定随机数。球面域扭曲和三频噪声控制林缘。Slot-DiT 每个推理档生成一次林下偏移和尺度模板。针叶、阔叶、灌木、蕨、巨石、倒木、小岩石和草丛各有 6 种形态、两档 LOD，共 96 张网格。
2. 在本块与周围 8 块重新求候选，跨面沿拓扑邻接折叠，在立方体角点只计实际存在的邻块。按稳定优先级比较球面弦距，先裁决主层再处理小尺度候选。树干硬半径与树冠间距分开，树冠允许自然交叠。跨块枝簇按最终方向定位唯一所有者。候选在生境拒绝前竞争，因此密度会比逐个贪心补位低。
3. 定根使用同一种子、轨道和网格分辨率演化到首个完整生态日的温湿场与群落。四种温度带和 11 项群系权重影响冠形、密度、阔叶比例与雪线。实时生物量、物候、死亡、风和季节着色继续使用当前世界。天气变化不会每小时重掷树的位置。
4. 逐点检查地质、坡度、局部曲率、汇水切割、冰雪和水柱。径向射线命中当前缝合碰撞三角形。保留双精度接触点，显示时另减埋深。树木沿径向微倾，按根半径乘坡度正切再加 4.5 cm 入土。岩块按坡角正弦埋入标称高度的 25% 至 45%。倒木沿近似等高线放置，校验两端，接触偏差超过 4 cm 乘实例缩放、地形缺失或斜率过大就拒绝。
5. [地被](../game/runtime/ground_cover.cpp)在 L19 缝合三角形上按面积取重心样本。草簇密度与高度受土壤、湿度、坡度、实际邻树遮阴和裸地影响，盐生草单独限高程。不要求父块已有灌木。细草使用锥形叶片和扫描卡片。草层在完整近邻就绪后生成，缓存区分未生成与空结果，并记录含对角混合 LOD 的地形校验值。拼接拓扑变化时边缘草簇会重新取样。
6. 按根部实际视距和独立优先级连续降低冠层保留率，大冠幅更易保留。计算预算分档只决定需预生成的候选上限。树木最远 1200 m，岩石和倒木 78 m，灌木和蕨 36 m，草层 16–31 m 逐步压低。几何切换距离分别为 34、16、16、11 m。可见斑块排序后按原型、LOD、物候、色调与视锥结果组批。城市 reserves 按实例占地半径避让。

## Windows 实测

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
