# OMG-CAR-001 前舱曲面验收

本轮在 OMG-NATURE-002 工作区继续开发，只改车辆建模、专用检查视角、车辆测试与文档。候选摘要为 `6b18d10bef4da6c573131cf18ca7d039c05b2d7dc58dbc8dab81c094115d3a2e`。基线在 build/nose/base 下保留。构建、测试和回读用同一组源文件。

```bash
sha256sum game/xiangzhou/car.cpp game/runtime/{main,walkable_view}.cpp tests/xiangzhou_vehicles.cpp | sha256sum
export CMAKE_BUILD_PARALLEL_LEVEL=2 SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy
source build/charenv && cmake --build --preset release --target omg_runtime omg_xiangzhou_vehicles_tests
ctest --preset release --no-tests=error -V -R '^(xiangzhou\.vehicles|runtime\.(xiangzhou|planet_unified|planet_unified_m2))$'
```

## 造型

前后端旧共用轮廓中包含尾门牌照凹陷，装饰线也在两端同时生成。改为独立前脸曲面，沿车头中央向两侧逐渐后退，发动机盖边缘用三次 Hermite 段连接。前灯、格栅和下进气口按相同的曲面法线偏移。调整挡风玻璃和车顶前沿，两车型沿用原车宽、车长、车高、轴距、轮胎和驾驶视点。后舱保留牌照凹槽及尾门缝。第一次细化曲面时，车翼交界出现局部翻面。收窄边缘圆角过渡后重新执行原判据，未放宽测试容差。

## 检查证据

- 独立测试工程师核对四个文件摘要，执行 xiangzhou.vehicles 通过，见 build/nose/qa.log。测试保留四轮落地点、外廓、法线切线、绕序、视线及物理回放，新增沿前舱中央截线检查斜率、凸度与前后高差。
- 额外 CPU 探针按五个高度水平切割两款车的前脸曲面，每层取 192 至 196 个交点。中央均最靠前，向每侧翼子板未检测到反向凹陷。电动车前保险杠主曲面最前点在车身坐标 x=1.798、z=0.322 米，越野车在 x=2.068、z=0.409 米。外廓还计入牌框紧固件。见 build/nose/qa-slice.cpp 和 qa-slice.log。
- 独立审查通过。审查提出读取驾驶存档后切换车外回放可能隐藏车窗。核对 game/runtime/planet_session.cpp 的加载入口，已有存档不能指定命名视角，故未加重复检查。
- 逐图检查 1280×720 的 04 车后、05 前侧与 06 侧面机位，另检查 build/nose/trail.png 和 trail-side.png。电动车与越野车均能看到下倾的前舱、向两侧包覆的灯组和向外弯曲的保险杠。第一轮前缘仍有明显横向折光，再次圆滑处理后减弱。灯角下方的贯穿竖线已消失。PNG 解码后逐行与 PPM 一致，核心及同步验证无警告或错误，见 build/nose/pixels.log。回读方式见[车辆机位](../../docs/DIFFUSION_WORLD.md#高清回读复现)。
- build/nose/locked.sha256 用于复核植被、路面、路缘、地表、材质着色器、01 至 03 回读及 GEMINI.md 保持原状。

## 生成开销

在本机 AArch64、GCC 15.2、现有 Release 缓存的 -O0 -DNDEBUG 参数下，同一探针分别链接本轮前后的车体生成器。预热后取三次生成中位数。网格差分改为复用已采样的顶点，省去邻点的重复曲面计算。见 build/nose/measure.cpp、measure.sh 及 perf.log。

| 车型 | 三角形数 | 顶点与索引字节 | 生成耗时（毫秒） |
|---|---:|---:|---:|
| 电动车 | 77,152 → 87,464 | 4,462,300 → 4,943,044 | 181.664 → 129.202 |
| 越野车 | 77,944 → 88,256 | 4,524,436 → 5,005,180 | 184.317 → 131.251 |

每车仍分九组材质，未增加贴图。上述耗时仅测 CPU 网格生成。离屏 Vulkan 使用 llvmpipe，未测实体显卡帧时。

## 运行回归

增量构建见 build/nose/mk3.log。四项 CTest 全部通过，xiangzhou.vehicles 用时 1.21 秒，runtime.planet_unified 用时 55.42 秒，runtime.xiangzhou 用时 149.87 秒，runtime.planet_unified_m2 用时 234.95 秒。三个运行时测试按序执行，未发现 Vulkan 验证错误。见 build/nose/test-*.log 和 build/release/xiangzhou-captures 下的日志。
