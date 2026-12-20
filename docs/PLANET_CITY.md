# Planet 落地城市 · 生成 Phase 3

## 范围和可复现入口

只通过 `--planet --planet-play` 进入已有的 GroundedDistrict。选址、道路、区划、步行和室内会话都沿用星球存档。五个 [机位](../game/runtime/planet_street_sites.hpp) 只设置离屏相机。脚下的城市、场景流送、门扇与车位仍来自实际降落会话。

Windows MSVC Release，GTX 1050 Ti，1120×720，默认种子，晴天 14 时，天气演进暂停。测绘地址为 region 1108，place 14891676709917541022，layout 6369173105672979586。规划图含 137 条道路、207 栋建筑，核心区替换 4 栋，保留 203 栋测绘建筑。基线为 `18c1c5e` 加 `b6a28a5` 的 DX12 输入签名修复与 `46e8850` 的相机书签。原版缺少室内过渡片元的两个输入，无法在此 DX12 调试层直接运行落地城市。

```powershell
cmake --preset dx12
cmake --build --preset dx12 --target omg_runtime omg_planet_city_tests
$dir = "build/planet-gen-p3-captures/replay"
New-Item -ItemType Directory -Force $dir | Out-Null
foreach ($site in "street_frontage","junction_furniture","city_overview","facade_closeup","slope_street") {
    $argsCity = @("--planet","--planet-play","--site",$site,"--headless","--size","1120x720",
                  "--weather","clear","--weather-speed","0","--hour","14","--no-hud","--ai-effort","low")
    ./build/dx12/omg_runtime.exe @argsCity --frames 2 --validation --capture "$dir/$site.png"
    ./build/dx12/omg_runtime.exe @argsCity --frames 120 --planet-stats "$dir/$site.csv"
}
```

## 材质与渲染

[离线工具](../tools/fetch_polyhaven_assets.py) 使用 Poly Haven 文件接口，原图和依赖散列见 [sources.json](../assets/textures/polyhaven/sources.json)。[资产来源](../assets/textures/polyhaven/PROVENANCE.md) 列出 CC0 作者、ID 与原始分辨率。执行 `python tools/fetch_polyhaven_assets.py --verify` 离线核对 [SHA256SUMS](../assets/textures/polyhaven/SHA256SUMS)。32 组共 96 张 PNG，新增 12 组各 1024²。两次离线烘焙的输出清单散列一致。运行时只从本地解码，检查 RGBA8、尺寸、CRC、色彩空间与贴图契约。

- 三张 4 列 3 行图集沿用现有材质槽。颜色为 sRGB，切线法线为线性 OpenGL Y+，线性 ORM 依次为遮蔽、粗糙度、金属度。三图同步翻行。非金属去除压缩串色，钢板保留金属度。街道附属的玻璃和灯具独立着色。
- 第一行是沥青、铺砖、混凝土路缘和红砖。第二行是冷灰砌块、清水混凝土、花岗岩和抹灰。第三行是木板、金属板、砾石屋面和陶瓦。花岗岩复用内部的 `limestone` 槽，原图为 `granite_tile_03`。
- [城市采样](../shaders/material/city.glsl) 用连续米制坐标估算足迹，限制 mip 采样边界。沥青、混凝土和碎石用旋转副层混合，法线转回原切线系。砌体保留灰缝走向，叠加竖向雨痕、墙脚湿暗与低频色差。道路恢复原有标线、轮迹与盲道参数。建筑高度不参与飞行水面粗糙度。
- 4096×3072×4 字节 × 3 张为 144 MiB，含完整 mip 链约 192 MiB。相对三套 1024² 三通道旧材质的约 48 MiB，等量替换时纹理载荷净增约 144 MiB。按 DX12 资源描述计算，未计上传暂存、分配对齐或其他场景仍持有的资源。

## 生成与通行约束

[地址风格](../engine/settlement/city_style.hpp) 用地点、建筑 ID 和用途推导开间、墙面、裙房、冷暖、阳台和屋顶设备。核心区用四套阳台节奏、开间变化、遮阳、木饰面和挑檐，店名与色板随地址稳定。独栋入口沿用实体门轴，门阶高度对应近景住宅。交互距离内商铺、办公楼、住宅切换到原有精装房间和门窗布局，近远窗格细节仍可能变化。测绘区共用屋面生成器，保留原实体门窗和室内照明。

主街采用 [候选生成](../game/settlement/walkable_props.cpp) 和 [铺装面裁决](../game/runtime/tree_pits.cpp)。两侧分开按地址排序，预留入口、门扇、视距、横道坡口、车位和至少 1.8 m 通行带。灯臂与树冠另算外廓。铺装向路缘排水，门廊和无障碍坡道处收坡。底面与实际人行道三角形裁切，按面积积分法线，拒绝缺面、过陡或不共面的候选。基座延至最低接触点以下 16 mm，树池顺坡开孔，五种阔叶原型按最窄箅口约束根颈。

## 实测

- 64 组核心街区、448 个地址倒序重放一致。36 个招牌名，7 种主材，每区 9 处文字无重名。207 栋测绘楼中 165 栋屋顶几何变化，6 种占优墙面，原玻璃顶点位置与 UV 保持。
- 默认落地街道有 7 棵树、10 盏灯、4 张长椅、3 组分类桶、1 根防撞柱、2 个配电柜、3 处花坛。30 处中 29 处有横坡。11 个入口净空、步行带、车道、车位、建筑与设施重叠检查未发现冲突。最小净宽 1.83044 m，最小埋深 16 mm，九点支承高程最大残差 9.85×10⁻⁸ m。这是上述地点的测量，不能外推为所有随机种子的实测。

## 验收记录

最终代码 `ce7315c`。MSVC Release 综合 CTest 乱序 245/245，按名核对保留上期 239 项，新增 `PlanetCityGen.*` 六项。DX12 预设 19/19，星球落地与起飞、驾车、进入测绘住宅、气候和存档恢复 `runtime.planet_unified` 与 `runtime.planet_unified_m2` 另测 2/2。街道、锚点、载入、车辆、存档和高层运动另外七项通过。无文件符号链接权限的 Windows 走 NTFS 目录联接拒绝测试，未覆盖真正的文件符号链接。DX12 与 Vulkan 各 20 个 SPIR-V 全部通过 Vulkan 1.3 校验，反射 ABI 22，清单逐项相同，21 个 DXIL 可反汇编。本轮未在 Linux 或 Vulkan 上实机目视。

本机原始文件在 `build/planet-gen-p3-captures/`。下表每行对应 `before/` 与 `accepted/` 下同名 PNG。已逐张读取。两版均开启 DX12 调试层，未见验证错误，仍报告渲染目标和深度清屏值不匹配的性能提示。

| 图像 | 检查结果 |
| --- | --- |
| street_frontage.png | 商住楼与玻璃办公立面、住宅入口字牌、树池、分色桶和长椅有明显区分。画面左端有一块招牌超出取景范围。 |
| junction_furniture.png | 斑马线、盲道、落坡口前方留空。防撞柱立在缘石内侧，长椅与灯柱分开，书店门前不再有遮挡门头的树冠。 |
| city_overview.png | 陶瓦深浅、女儿墙和机房布置不同。修复右上方地形黑块及交接圈点阵，远树黑边减轻。远端低细节地面偏灰，树冠呈零散小点，部分塔楼窗带仍较相似。 |
| facade_closeup.png | 面包店文字无遮挡，侧墙砌体、铺装和沥青集料可辨。玻璃反光偏亮，未见明显凹凸倒置或沥青油亮。法线方向另以离线高度梯度和通道校验复核。 |
| slope_street.png | 独栋底层抹灰、上层木纹、三级门阶与坡面衔接。修复平檐侧面竖瓦，近处路灯底座连续贴地。这里是排水横坡加住宅坡地，未覆盖高纵坡山城。 |

门窗专项 `HomeStreet|HomeDoors|HomeGlazing|HomeControls` 23/23 通过。独立复测六个城市测试和 40 个着色器，日志为 `build/p3-independent-ce7315c*.log`。原始测试记录见 `build/p3-release.log`、`build/p3-dx-final.log`、`build/p3-home.log`、`build/p3-extra.log` 和 `build/p3-unified.log`。

### 帧时与成本

GTX 1050 Ti，DX12 离屏。计时关闭验证与回读，每组 120 个 run 帧，丢弃前 20 帧，p50 取中位数，p95 取升序第 95 个。首轮基线期间其他 GPU 工作负载接近饱和，保留 `before-time`，未用于下表。负载回落后按机位交错运行基线 `before-pair` 与中间版本 `after-pair`，修复测绘圈过渡后另跑最终版 `accepted-time`。下表比较重测基线与最终版，单位 ms，原始三组汇总见 `timings.csv`。

| 机位 | 整帧 p50 前 → 后 | 整帧 p95 前 → 后 | GPU p50 前 → 后 | GPU p95 前 → 后 |
| --- | ---: | ---: | ---: | ---: |
| 主街 | 32.78 → 32.21 | 36.52 → 33.60 | 31.38 → 30.81 | 34.54 → 31.05 |
| 路口 | 27.00 → 21.84 | 30.36 → 23.06 | 25.58 → 20.39 | 28.69 → 21.10 |
| 俯视 | 39.63 → 41.58 | 41.18 → 42.92 | 38.00 → 39.94 | 39.72 → 40.74 |
| 立面 | 23.36 → 20.24 | 28.02 → 21.30 | 21.06 → 18.84 | 22.66 → 19.44 |
| 坡街 | 23.69 → 24.89 | 24.77 → 25.89 | 22.23 → 23.27 | 22.81 → 23.84 |

首个 run 帧从 1.50–1.68 秒升至 2.11–2.93 秒，包含首批资源解码、建图集、上传和街区生成。以上为实机固定视角样本，无法单独归因到某一种材质，也无法代表行驶中动态流送的最差耗时。
