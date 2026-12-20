# 行星地形与生态的条件流匹配

同一个 `--planet` 会话在轨道、近地与 `--play` 街区之间切换。地形网格和碰撞面由同一次生成任务发布。自然物在已发布的三角形上落地，街区场景用测绘锚点把它们变换到本地坐标。建筑、道路和测绘地面仍由城市系统管理。

## 共享推理与离线训练

[omg_diffusion](../engine/diffusion/dit.hpp) 提供 CPU 推理。住宅、商业、地形、自然物共用 PCG32 高斯初态、时间编码、条件调制的 RMSNorm、多头注意力、GELU 前馈和 Euler / Heun 积分。[旧头文件](../engine/hillside/model/dit.hpp) 只转发到新模块。

- `OMGMIC01` 和 `OMGMIC02` 保留 48 字节头、既有维度推导及楼梯井约束。楼梯井锁定只适用于对应的住宅格式。
- `OMGMIC03` 以小端编码，前 48 字节依次存放魔数、版本、字节序标记、槽数、宽度、层数、头数、类别数、张量数及 64 位文件长度。在偏移 48 和 52 处各追加一个 32 位字段，分别存条件数和特征数。张量表从偏移 56 开始，有 `8 + 12 × 层数` 项，每项 24 字节。载入器检查维度、形状、数据范围、重叠和非有限值。最大 64 槽、宽 128、4 层，头数须整除宽度。
- 各域按首次使用同步加载只读权重，路径由 CMake 在配置时指向源码树的 `assets`。模型维度与调用方不一致时抛错。地形工作线程复用可容纳 Ultra 的 Arena，生态按档在生成模板时短暂使用 Arena。权重、帧实例、几何、任务与缓存的分配在采样之外。
- [训练器](../tools/flow_train.cpp) 用 C++23 实现一个双头、宽 32 的残差块、解析反向传播和 AdamW。对模拟样本 x、独立标准高斯 z、均匀时间 t 拟合 `(1-t)z + tx` 处的速度 `x-z`。学习率按余弦从 0.00325 降至 0.00025，矩阵权重衰减 0.01。训练和验证分别用种子 74821 和 92173。每个模型在线生成 24,000 例，固定 128 条独立留出路径，每 250 步记录一次。
- 重新读取 FP16 文件后，以推理核心复测验证 MSE，并写出 `OMGGLD03`。该轨迹是同一模型的回归基准。它保存首个验证样本的条件、时间、输入、隐藏层、速度和种子 74821 的完整 12 步 Euler 轨迹。留出集检验训练收敛，轨迹检验推理变化。模拟数据与真实地貌、林分的差距尚未用实地观测量化。

## 地形

[物理骨架](../engine/terrain/surface.cpp) 仍决定板块、海陆、隆升、台地、河谷和测绘采样。11 级及以上有干地的瓦片调用[地形投影](../engine/terrain/diffusion_terrain.cpp)。种子依赖世界种子、面、级别和块坐标，拼接掩码只改变三角剖分。4×4 空间序列输出相对起伏、裸岩、沟蚀和沉积。插值到 17×17 网格后，起伏幅度上限取网格间距的 0.72 倍、原高程四分之一和 48 米中的最小值。

边界顶点沿用同一全局整数地址计算的位置、法线和颜色。残差在四格内平滑衰减，角点叠乘两个方向的权重。2:1 拼接继续使用既有扇形三角带。水域保持原值，近岸衰减，坡角正弦不超过 0.045 的平缓测绘点保持原高程。内点法线按真实球面网格的位移梯度修正。网格顶点从双精度碰撞点减原点后转为单精度，两者共享同一套索引。细节换级时内点仍可能移动。

片元材质使用 `metalRough.x` 的非负水权重和 `y = 1 + 高程 / 65536` 的行星区间。岩层随投影后高程变化，坡面与积雪限制裸岩，片元足迹限制高频层理。气候继续控制湿润、积雪和植被色。材质细纹不改变碰撞几何。训练数据和数值见[地形资产](../assets/terrain/README.md)。

## 生态

Planet Phase 1 将树、石和倒木的主分布交给球面分层候选与邻域竞争。Slot-DiT 仍读取[生态权重](../assets/nature/README.md)，按推理档一次生成林下偏移与尺度样本，供各处独立的枝簇种子挑选。原有整块预测、向内缩边界与远处整块跳采已移除。布点、接地、材质预算及回读见[星球自然生态](FOLIAGE.md)。

## 构建与回读

在配置了 GoogleTest 和 `OMG_GRAPHICS_TESTS=ON` 的构建目录执行。Alpine 工作区先执行 `source build/charenv`。训练器按目标单独构建，正常运行直接读取随附权重。复训会改写二进制文件，具体命令见两份资产说明。

```bash
cmake --build build/release -j 1 --target omg_runtime omg_diffusion_terrain_tests omg_diffusion_nature_tests
ctest --test-dir build/release -j 1 -V --no-tests=error -R '^diffusion\.'
p=build/diffusion-planet-previews
mkdir -p "$p"
capture_planet() {
    local name=$1
    shift
    build/release/omg_runtime --planet --headless --validation --frames 1 --size 960x640 \
        --capture "$p/$name.ppm" --planet-stats "$p/$name.csv" "$@" >"$p/$name.log" 2>&1
}
capture_planet 01_diffusion_mountain_ridge --terrain-only --site ridge --environment 31
capture_planet 02_diffusion_canyon_valley --terrain-only --site gorge --environment 31
capture_planet 03_diffusion_forest_nature --terrain-only --site forest --environment 30
capture_planet 04_unified_planet_play_horizon --play --no-hud --ai-effort low
```

回读格式为 P6 PPM，交付的 PNG 只做无损封装。前三组以默认 High 档关闭城市图层，最后一组开启统一街区。四组均使用同一条行星地形和生态调用路径。`--planet-stats` 在 `lod` 后依次写入冠层树、次生树、灌木、草蕨、苔石、倒木与岸带或高山岩块的可见实例数。

## 自然物的网格和 PBR 材质

[原型库](../game/runtime/nature_meshes.cpp)使用米制局部 Y 轴朝上。扫描巨石与各类形态、树皮和叶片图集、LOD 和材质占用见[星球自然生态](FOLIAGE.md)。枝叶使用 0.875 标记，颜色和投影共用裁剪函数。叶面反射率 F₀ 为 0.032，正面粗糙度限制在 0.50 至 0.65，背面为 0.72 至 0.82。

### 街区路面

[路面和草地生成器](../game/runtime/surface_maps.cpp)在环绕边界上生成三套 1024² 材质，使用颜色、切线法线与 ORM。沥青和草地各重复于 3 米，混凝土重复于 2 米。测绘路网和七地块街道共用[倒角截面和材质编号](../engine/settlement/paving_surface.hpp)。统一街区的道路与交叉口共用街区局部平面坐标（米），铺装截面与行驶高度共用同一条测绘路段的宽度、路拱和路缘参数。着色器由横向车道比例推算车辙与排水边缘，用骨料纹理控制油漆磨损。路缘在截面上分面，单块接缝、板缝和污渍由着色器计算。

街区沿用地块颜色差异，按路面距离混合土壤。[Verge](../game/runtime/verge.cpp)从道路、人行道、入口和建筑的投影包围盒计算净空，按地表网格三角形插值草簇根部。仅当至少一个顶点的净空超过它到根部的距离加整簇水平半径时才投放。近树冠和路边密度较高，20 至 31 米渐隐。该保守规则会在斜向边缘留出额外空地。

[车体](../game/xiangzhou/car.cpp)按 `vehicles::spec` 参数建模。电动车 87,464 个三角形，越野车 88,256 个，均分九组材质。车漆和车窗使用与当地天空方向一致的解析反射，车内视点隐藏本车外层着色玻璃，保留玻璃投影。车轮与车身共用变换，未做独立转动。车漆、合金、塑料和灯组使用材质参数，轮胎共用一套 512² 胎纹贴图。三套路面与草地加轮胎新增 40,894,464 字节基础数据，含完整 mip 链为 54,525,936 字节。加上 11 套自然物和内置角色最多 16 套，最多 31 套自定义描述符，帧池上限为 128 套，默认集合另计。

### 街区立面与阳台

[测绘公寓](../engine/settlement/buildings.cpp)按退台后的实际立面宽度划分开间，先确定本层两端的阳台位置，再生成墙垛、窗台和玻璃。阳台门的开口下缘与楼层标高相同，普通窗保留窗下墙和挑出窗台。带窗在阳台门处断开。入户时按房间裁切开口，街面简模与室内模型都按裁切后的门洞生成挑板和护栏。既有存档会校验开口布局，发生变化的旧户型可能无法载入。

[街面外壳](../game/settlement/walkable_facade.cpp)与[已载入的混合楼](../game/highrise/mixed_upper.cpp)使用 26 毫米下轨、深色门框、拉手和双扇玻璃。测绘公寓与混合楼共用[护栏分段](../engine/settlement/balcony.hpp)，立柱从板面直接升到扶手，底横杆之间装竖杆或带框着色面板。七层起的测绘公寓采用交错阳台和实色面板，远景只保留三面护栏轮廓。混合楼沿用实体玻璃碰撞，未新增出入阳台的玩法。

[立面材质](../shaders/material/facade.glsl)按开间的实际宽高比，将视线投向后墙、侧墙、顶棚和地板，取最先命中的表面。商铺在室内增加暖色背板、货物轮廓和近处柜台。办公玻璃采用较冷的镀膜色，柱与楼板边缘位于玻璃后方。住宅和阳台门保留深色室内与窗洞阴影。这三类简模均不生成百叶或窗帘。反射按当地天空方向、雾色、太阳和街面亮度计算，掠射角的菲涅耳反射更强。街面采用解析环境近似，无法映出具体车辆或对街建筑。已加载的透明店面仍显示真实室内几何。

[玻璃用途编码](../engine/settlement/glazing.hpp)沿用 ABI 12 的两通道材质参数。负值的第二通道取绝对值、取整数后减一得到标志。第 0–1 位为色调，第 2 位为办公，第 5 位为商铺。实窗的第 3 位标记阳台门，第 4 位表明已有实体窗梃，避免再次绘制横梃。远景代理的第 3、4 位分别标记阳台交错与遮阳翼，第 6 位起记录阳台开间数。简模玻璃按每个洞口归一化纹理坐标，横向与外立面朝向一致。


### 高清回读复现

沿用前文的 capture_planet 函数，将尺寸改为 1280x720 并把输出目录设为 build/realistic-nature-previews。下列三处近景仅设置相机位置、朝向和俯仰，保留默认世界种子和扩散输出。街景通过统一街区的道路驾驶回放到达林荫路。

```bash
# 使用独立临时检查点，从林分东南侧观察。固定 74821 种子、1.75 米眼高。
slot=$(mktemp -d)/eye
cat > "$slot.0" <<'POSE'
10428819018420232755
OMG-P4-1 1-74821-1-1-4708598820135501824 2 -0.098401040772649273 -0.089580220081637449 0.99110676485683669 -0.8849999999999999 1.75 1
4 19 229114 232058 1
POSE
capture_planet 01_forest_closeup --terrain-only --site woodland --environment 27 --world-state "$slot"
capture_planet 02_canopy_detail --terrain-only --site canopy --environment 33
capture_planet 03_rock_log_ground --terrain-only --site deadwood --environment 28
capture_planet 04_unified_planet_street_nature --play --xiangzhou-view roam --no-hud --ai-effort low
capture_planet 05_vehicle_road_closeup --play --xiangzhou-view vehicle --no-hud --ai-effort low
capture_planet 06_vehicle_side_profile --play --xiangzhou-view vehicle-side --no-hud --ai-effort low
capture_planet 07_intersection_closeup --play --xiangzhou-view intersection --no-hud --ai-effort low
capture_planet 08_buildings_facade_closeup --play --xiangzhou-view facades --no-hud --ai-effort low
```

04 至 06 使用同一段电动车驾驶回放。另可用 `--xiangzhou-view trail` 和 `--xiangzhou-view trail-side` 在停车位检查越野车前侧和侧面。两车的前保险杠、前灯和引擎盖共用连续曲面，前缘以三次 Hermite 曲线过渡。牌照凹槽与尾门竖缝仅用于车尾。
