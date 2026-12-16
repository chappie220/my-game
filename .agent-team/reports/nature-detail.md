# OMG-NATURE-002 细叶、地表与车辆验收

本轮以工作区的 OMG-NATURE-001 为基线。没有提交或推送。林冠、地表和车辆先在隔离工作树开发，主工作区完成接口集成、着色器、街道、回放、验收与迭代。源文件及测试共 28 项，最终摘要为 `a8f0c8be9034bee19cb18e8bfcd2c09af3379ce00d26716b7b7b5f283b525ade`。以下命令在仓库根目录用 Bash 复核。

```bash
sha256sum CMakeLists.txt engine/settlement/{pavement.cpp,paving_surface.hpp} game/runtime/{core_street.cpp,core_street.hpp,environment_view.cpp,main.cpp,nature_assets.hpp,nature_meshes.cpp,nature_textures.cpp,planet_city.cpp,planet_city.hpp,surface_maps.cpp,surface_maps.hpp,verge.cpp,verge.hpp,walkable_view.cpp} game/settlement/{walkable_targets.cmake,walkable_terrain.cpp} game/vehicles/vehicles.hpp game/xiangzhou/{car.cpp,presentation.cpp,presentation.hpp} shaders/{lighting/brdf.glsl,material/mesh.frag} tests/{city_roads.cpp,diffusion_nature.cpp,xiangzhou_vehicles.cpp}  | sha256sum
source build/charenv
export CMAKE_BUILD_PARALLEL_LEVEL=2 SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy
cmake --build --preset release
for module in build/release/shaders/*.spv; do
    spirv-val --target-env vulkan1.3 "$module" || exit 1
done
ctest --preset release -V --no-tests=error -R '^(Planet|texture\.contract$|diffusion\.(terrain|nature)$|xiangzhou\.vehicles$|CityRoads\.|walkable\.street_geometry$|planet\.(roam|unified_anchor|world_save)$)'
ctest --preset release -V --no-tests=error -R '^runtime\.(texture_pbr|planet|environment|planet_unified|planet_unified_m2|xiangzhou)$'
```

## 设计与取舍

[材质、几何和回读说明](../../docs/DIFFUSION_WORLD.md#细叶树冠车辆和路面)列出三角形数、贴图格式、投影和驾驶视点。新增材质用独立种子生成，不引入资源下载。普通车漆和车窗分别用顶点编号 9、10，测绘道路和地表用 11 至 16。渲染器、车辆运动公式、碰撞尺寸及世界存档格式均未改动。车灯使用自发光材质，不增加动态灯。车体使用一档网格，九个材质各一次可见提交，投影另计。街区在视锥外仍保留可能投影的物件。

## 验收记录

- 构建环境为 Alpine Linux、AArch64、GCC 15.2。沿用本机已有 Release 缓存，通用选项为 `-O0 -DNDEBUG`，纹理、扩散推理和路侧投放单元使用 `-O3`。构建见 build/detail-build6.log。shader_build.py 完成反射和接口检查，17 份 SPIR-V 逐一通过 Vulkan 1.3 校验并与 ABI 12 清单的 SHA-256 相符，见 build/detail-spv.log。
- 独立测试工程师在最终快照执行 52 项 CPU CTest，通过 52 项，耗时 89.70 秒。见 build/detail-qa-final.log。两车的外廓和四轮接地点与规格误差小于 0.00001 米。路面检查覆盖米制坐标、标线、截面、路口流形与接缝。针叶和阔叶底图的 alpha 大于 127 的比例分别为 32.7541% 和 28.0218%。
- 独立审查在 c03dba7e 发现第一人称车窗会遮住视线、旱地基础着色会覆盖地块颜色、无植被地表会受到林地天光衰减影响。候选 a8f0c8be 改为单独处理驾驶员视点和车窗可见性，保留地块色差，用实际覆盖权重控制林地法线及天光。独立复审通过。两款车的驾驶员前向射线仅命中玻璃，已通过 CPU 回归。未实测桌面按键切换。
- 描述符按图像三元组去重，默认角色及全部新旧材质合计上限 31/128，另有默认集合。该值是资源上界。内置角色之外的用户模型取决于其材质数量。

## 逐图检查

五张均为 1280×720 单帧离屏回读，使用 `--planet --headless --validation`，Vulkan 核心和同步验证未报告警告或错误。解码 PNG 后逐行与原始 PPM 比对，见 build/detail-pixels.log。以下文件位于 build/realistic-nature-previews。

| 文件 | 观察与调整 |
|---|---|
| 01_forest_closeup.png | 林地覆盖曾随屏幕差分出现斑驳带。改用插值地表法线控制坡度和距离渐隐后，中景连续，前景保留草丛间的土壤纹理。 |
| 02_canopy_detail.png | 左侧枝条间可见天空，叶片细小且呈黄绿至深绿，原有浅灰卡面消失。右侧针叶丛边缘不再沿纹理边界截断。 |
| 03_rock_log_ground.png | 检查年轮和裂纹、苔石、蕨叶、草簇与落叶层的接触和色差。 |
| 04_unified_planet_street_nature.png | 重调沥青亮度、补足地方道路虚线和边线、降低草簇高度并增加分布差异。步道和车道未见草簇侵入。保留既有沿道路中心线的驾驶回放，车辆会跨在虚线上。 |
| 05_vehicle_road_closeup.png | 与 04 使用同一运动状态。调整保险杠饰条采样和车门缝宽度，检查车窗密封边、头灯、轮拱间隙、辐条与接地阴影。 |

实际观察仍可辨认重复树形和远处简化建筑。天空反射采用解析近似，车窗不反射邻近建筑。车辆使用同一车身变换，车轮没有独立滚动和转向。单帧回读无法评估运动中的亚像素闪烁或细节层级切换。

另用独立输出路径重放七地块街区，检查 build/detail-core/current-street.png 与 current-drive.png。原始 PPM 与 CTest 对应画面的摘要相符，步行和车后视角均能辨认车道纹理、路缘和人行道板缝。早期构建目录另存有旧回读，已按摘要排除。

## 运行时

六个 GPU 标签 CTest 均独立串行运行。初次连续执行在行星测试期间被执行环境终止，另行完整重跑。最终与 CPU 共 58 项通过。详见 build/detail-test-*.log 和 build/release/xiangzhou-captures/*.log。未发现 Vulkan 验证错误。

| 测试 | CTest 耗时（秒） |
|---|---:|
| runtime.texture_pbr | 6.89 |
| runtime.planet | 102.72 |
| runtime.environment | 103.74 |
| runtime.planet_unified | 50.03 |
| runtime.planet_unified_m2 | 225.39 |
| runtime.xiangzhou | 146.43 |

## 成本

以 Vulkan llvmpipe（LLVM 22.1.3，API 1.4.354）离屏执行，1280×720，每个场景两轮，每轮 7 帧。每轮去掉启动和首个完整管线帧，合并第 3 至 7 帧共 10 个样本，除单列轮次外均为中位数。原始数据见 build/detail-{before,after}-{forest,street}-{1,2}.csv。可用以下命令复测当前版本。

```bash
for round in 1 2; do
    for scene in forest street; do
        args=(--play --xiangzhou-view roam --no-hud --ai-effort low)
        if [ "$scene" = forest ]; then
            args=(--terrain-only --site forest --environment 30 --paused)
        fi
        file=build/detail-repeat-$scene-$round
        build/release/omg_runtime --headless --planet --size 1280x720 --frames 7 \
            "${args[@]}" --profile "$file.csv" --planet-stats "$file-stats.csv"
    done
done
```

| 项目 | 林地基线 | 林地本轮 | 街区基线 | 街区本轮 |
|---|---:|---:|---:|---:|
| 绘制次数，含投影与后处理 | 260 | 260 | 158 | 153 |
| 第 1 轮帧时（毫秒） | 1,369.31 | 1,463.99 | 2,205.18 | 1,959.77 |
| 第 2 轮帧时（毫秒） | 1,076.72 | 1,458.53 | 1,494.09 | 1,940.50 |
| 合并帧时（毫秒） | 1,314.690 | 1,460.725 | 1,595.795 | 1,952.710 |
| P95，十样本最近秩等于最大值（毫秒） | 2,392.00 | 1,510.57 | 2,639.79 | 2,126.85 |
| CPU 更新（毫秒） | 154.527 | 119.228 | 131.739 | 35.956 |
| 前帧设备时间（毫秒） | 1,282.505 | 1,459.910 | 1,724.545 | 1,946.495 |
| 前帧 PBR（毫秒） | 1,076.155 | 1,249.130 | 1,106.705 | 1,290.970 |
| 前帧阴影（毫秒） | 188.256 | 181.976 | 241.767 | 238.130 |
| 跟踪到的设备本地分配（字节） | 133,332,820 | 150,315,316 | 337,874,948 | 415,734,940 |

林地和街区合并帧时增加约 11.1% 和 22.4%。基线首轮与其他 CPU 工作重叠且离散度高，单看第二轮增加 35.5% 和 29.9%。帧时主要受 PBR 区段影响，绘制次数减少无法抵消像素与几何开销。设备本地分配增加 16,982,496 和 77,859,992 字节，包含网格与纹理，不含 CPU 贴图副本。软件设备使用系统内存，未测独显物理显存、桌面交换链或目标 CachyOS 硬件，不能从这组短样本推断硬件帧率。

## 工程检查

`git diff --check`、Studio 项目校验和 12 项 Python 测试通过。文档检查器曾将命令行正则中的方括号和分组识别为链接，改用转义点后重跑通过。由于当前目录未配置 Codex 项目信任，使用构建目录下隔离的 CODEX_HOME 加载仓库配置与角色副本，检测到 21 项技能、22 个角色、并发上限 3，见 build/detail-studio.log。未更改用户配置。
