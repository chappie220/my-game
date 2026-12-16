# OMG-STREET-001 街面建筑与路口验收

在 main 工作区接续中断的任务。基准提交前缀为 `af5a681`，重启后接收的 25 项源文件清单摘要为 `b7769b96d45121ff489601f90d733e7821f8a8c1eb21ec32a322609e98485c6b`。最终候选有 30 项，摘要为 `db83f667023f6c6c522a7692bef65f7ac0b5b7ba4262ad191e7129b702898a25`。使用以下命令按顺序复算，文档和运行产物不参与摘要。

```bash
sha256sum CMakeLists.txt engine/settlement/{buildings.cpp,balcony.hpp,pavement.cpp,paving_surface.hpp} game/highrise/mixed_upper.cpp game/runtime/{core_street.cpp,core_street.hpp,highrise_view.cpp,home_mesh.cpp,home_details.cpp,home_street.cpp,main.cpp,planet_city.cpp,surface_maps.cpp,surface_maps.hpp,walkable_view.cpp} game/settlement/{planet_roam.cpp,planet_roam.hpp,walkable_facade.cpp,walkable_facade.hpp,xiangzhou_site.cpp,xiangzhou_site.hpp} shaders/material/{mesh.frag,facade.glsl} tests/{city_roads.cpp,diffusion_nature.cpp,envelope.cpp,mixed_validation.hpp,planet_roam.cpp} | sha256sum
```

## 实现与复核

- 测绘建筑原来先画通长窗下墙，再独立挑出阳台。栏杆只有单面水平条，端部缺立柱。现按每个退台的开间排布确定门洞，板顶与楼层齐平。普通窗保留挑出窗台。门窗、投影和远处解析立面沿用同一层号。门框、玻璃反射和纱帘见[街区立面](../../docs/DIFFUSION_WORLD.md#街区立面与阳台)。
- 混合楼原来在简模保留 54 厘米窗台，室内模型保留 52 厘米或厨房窗台。两条路径改为落地双扇，压低装饰腰线并用同一套立柱和上下横杆尺寸。近处测绘住宅随房间裁切重建挑板、护栏和门扇。没有更改角色通行规则、道路、车辆、植被、地面或相机。
- 原任务的路口与两端接缝沿用恢复时的实现。车行面与交叉口共用街区平面坐标，行驶高度与可见铺装共用断面。回归覆盖多路口裁切、双向标线、短接入段以及街区两端和变宽处的单层铺装与高度。
- 独立审查员 independent-code-reviewer 核对源文件、材质生产与消费、建筑层级和路网契约。首轮指出远景护栏缺失，补全三面轮廓并加入远景断言后，复核最终 30 项摘要通过。存档格式保持不变，旧住户的开口尺寸或数量变化会触发布局指纹不匹配，未迁移旧户型。

## 资源开销

在本机 AArch64、Alpine Linux 的既有 Release 配置（GCC，`-O0 -DNDEBUG`）分别链接恢复时与修复后的建筑生成器。固定单地块、公寓、阳台权重 1，每组连续生成 24 个身份的近景建筑。各预热一次，以下为后三次中位耗时，不含着色、提交和渲染。数据见 `build/street/balcony/{bench.cpp,baseline.log,candidate.log}`。

| 楼层 | 顶点与索引总字节 | 生成耗时（毫秒） |
| --- | ---: | ---: |
| 5 | 10,615,448 → 13,946,928 | 184.748 → 244.960 |
| 18 | 16,375,016 → 21,007,416 | 291.123 → 367.589 |

早期全杆件方案超出塔楼预算。高层改为分段面板并合并相邻普通带窗，保留原有近景 24,000 和远景 4,500 索引上限测试。离屏验证使用 llvmpipe，未测实体显卡帧时。

## 构建与独立测试

本次在 1.9 GiB 内存的 Alpine Linux 主机恢复临时依赖，使用原 Release 缓存和单任务构建。运行时测试和截图按顺序执行。工作区证据目录为 `build/street/balcony/`。没有提交构建输出。

```bash
source build/charenv
export TMPDIR="$PWD/build/detail-tmp" SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy
cmake --build build/release -j 1 --target omg_runtime omg_settlement_tests
cmake --build build/release -j 1 --target omg_home_tests omg_mixed_motion_tests omg_planet_roam_tests omg_xiangzhou_vehicles_tests
for shader in build/release/shaders/*.spv; do
    spirv-val --target-env vulkan1.3 "$shader" || exit 1
done
ctest --preset release -j 1 --no-tests=error -V -R '^(Envelope.*|CityRoads.*|CityLots.*|HomeStreet[.].*|HomeDetails[.].*|planet[.]roam|xiangzhou[.]vehicles)$'
build/release/omg_mixed_motion_tests "$PWD/assets" 1 4 5
ctest --preset release -j 1 --no-tests=error -V -R '^runtime\.(planet_unified|planet_unified_m2|xiangzhou)$'
```

- 增量编译和链接成功，见 `build.log`、`linked.log`。17 个 SPIR-V 模块通过 Vulkan 1.3 校验，清单 ABI 12 和所有 SHA-256 均匹配，见 `spirv.log`。没有改变顶点输入、绑定或推送常量。
- 独立测试工程师 test-engineer 在执行前后核验了最终候选清单。42 项 CPU CTest 全部通过，用时 39.85 秒。包括 Envelope 6 项、CityRoads 9 项、CityLots 11 项、HomeDetails 8 项、HomeStreet 6 项以及 planet.roam、xiangzhou.vehicles，见 `qa.log`。阳台专项对照楼层下缘、玻璃、板顶、柱脚、扶手和远景护栏顶，普通开间另验窗台高度。

## 离屏目视检查

三张图使用相同种子、布局 17763821438421810622 和原相机参数，按[高清回读复现](../../docs/DIFFUSION_WORLD.md#高清回读复现)在 `build/realistic-nature-previews/` 输出。三张均为 1280×720，启用核心及同步验证，未见验证错误或警告。解码 PNG 与 PPM 逐行一致，见 `pixels.log`。

- `08_buildings_facade_closeup.png` 中灰楼正面上下两段共八个阳台。滑门与挑板之间没有窗下墙，中间普通窗仍有凸窗台。首轮侧栏背面泛蓝，修正双面受光后立柱、两道横杆和转角清楚。上层仰视可见板底和边缘。左边缘仅露出侧栏，不能凭这一视角判断门洞。
- `05_vehicle_road_closeup.png` 远处楼角可见成组栏杆，车身、车轮和铺装保持原貌。与重启前逐像素比较，变化集中在第 0 至 215 行。
- `07_intersection_closeup.png` 两侧街角均可见阳台，近侧斑马线、路缘转角和沥青交接连续。首次进程在加载时收到终止信号，独立重跑完成。第 200 行起与原图逐像素一致。远处五金尺寸小于像素，门拉手和下轨的验收另有几何测试与近景。

## 运行回归与交付

- 单任务运行 `runtime.planet_unified`、`runtime.planet_unified_m2`、`runtime.xiangzhou`，分别用时 57.06、216.91、140.81 秒，三项全部通过。当前候选的空中、驾驶与室内存档均重启成功。包含三张近景在内，16 次 Vulkan 初始化启用核心及同步验证，日志未检出 VUID、验证错误或警告。见 `runtime.*.log`、`build/release/xiangzhou-captures/*.log` 与各 PNG 同名日志。
- `streamed.cpp` 链接运行时外壳对象，逐个检查 5 层混合楼的 8 个阳台。玻璃高度 2.57 米，门洞下方无石材或砖墙阻挡，每处均有独立的板、立柱、连续扶手和拉手。已载入场景另用种子 4 检查 16 户、2 家商铺和上下楼各 72 段。见 `streamed.log`、`mixed-final.log`。
- 本轮保护清单中 18 项代码与图片校验一致，包括路口、沥青与草地材质、车辆、植被和 01、02、03、04、06 原图。会话期间外部更改了 `GEMINI.md`，本轮未编辑或回退该文件。
- 完成任务卡后，`python3 tools/validate_studio.py` 通过（21 项技能、22 个角色、36 项任务），`python3 -B -m unittest discover -s tests -p test_studio.py` 的 12 项测试及 `git diff --check` 通过，见 `static.log`。
