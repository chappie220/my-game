# OMG-WEATHER-001 天空与天气第一期验收

基准为 `6376fa703d4b36af853fd8faf48e273740848423218f14c888d2694fa0fa5a54`。studio-cto 集成，environment-engineer 负责环境内核，gameplay-engineer 负责运行时，test-engineer 编写独立测试并做数值复算，independent-code-reviewer 做静态复核。未提交或推送。

## 候选与执行环境

源码摘要由 `bash build/weather-check/hash.sh` 生成。对 engine、game、shaders、tests、tools 下的 cpp、hpp、frag、vert、glsl、py、cmake 文件按路径字节序逐个求 SHA-256，再将结果和 CMakeLists.txt 的内容合并求 SHA-256。

- 首轮为 `eaf1d15e5a74da1511952e07a3e0533c89946493119a9be3756b8e9f20edaddd`。
- 修订版为 `19560d7375e09e893db27af5131944457d819784da5bd72804b098a30db13233`。第二轮远端摘要与本地一致。其后仅在 tests/atmosphere.cpp 的单条条件断言外加花括号，消除 GCC 的悬空 else 告警。该文本调整未重新编译。工作区摘要为 `59ebf21863450ad7e191d01886b44f5802df947384f02e391204a20abf6b17ef`。
- 两轮均为 Colab 8 核、50 GiB、Ubuntu、GCC 14.2、Release、Ninja 并发 8，开启 OMG_GRAPHICS_TESTS。构建在 Colab 执行，本机仅运行轻量 GLSL 语法检查、脚本及静态核对。图形证据来自 Mesa llvmpipe，未测独显或窗口呈现。

## 编译及测试

两轮均成功构建全部目标，以 spirv-val 对 17 个 Vulkan 1.3 模块逐个验证。两轮的 `env.atmosphere` 10 个用例、CityRoads 和 Envelope 共 17 个用例全部通过。构建保留原 shop/store.cpp 货架排序的 GCC 数组边界警告。

首轮 `ctest --preset release -j 8 -LE gpu --no-tests=error --output-on-failure` 共 397 项，394 项通过。第二轮在叠加改动前使用 git archive 导出的原始基准重新编译这两个测试目标，复现以下三项失败。未改动原有测试或放宽阈值。

- CityMorphology.FrontagesKeepFullConflictAndSightEnvelopeClear 的外形多样性比较为 664 对 666。
- HomeSession.StreetAndExposedSoilBothReachTheHillsideDoor 和 HomeSession.CrossTheOpenDoorAndWalkAroundTheShelfToAWindow 均无法为给定地址选择可步行建筑。

首轮 `runtime.planet_unified`、`runtime.planet_unified_m2`、`runtime.xiangzhou` 和 `runtime.texture_pbr` 均通过。12 份回读日志均启用核心与同步验证，未检出 VUID、验证错误或警告。本地控制进程中断后重新连接同一运行实例，接续首轮测试并取回日志，退出时停止实例。首轮记录在 `build/weather-check/burst1.log`、`finish1.log` 与 `first/verification/{cpu,gpu}.log`。第二轮基准复现和编译记录在 `build/weather-check/second/verification/`。

## 首轮目视检查

逐张核对 1280×720 的 PNG 并与本地最终保存的 12 张文件逐字节比较。下列观察只适用于首轮。街景使用 `--ai-effort low --no-hud`。高纬使用 `--site aurora --weather clear --hour 22`，轨道使用 `--site high --weather light-rain --hour 13`。

| 文件前缀 | 观察 |
|---|---|
| 10 | 低云和卷云均为 0，天空无云，蓝色偏浅 |
| 11 | 阴天确实减弱日照，云底层次不足 |
| 12 | 日落有暖光与云隙，局部条纹、抖动可见 |
| 13 | 月面亮部、星点和楼窗可见，近景太暗，路灯不在构图内 |
| 14 | 浓雾显著降低能见度，楼缘出现点状暗线 |
| 15 | 橙褐沙尘遮蔽街道，轮廓也有暗线 |
| 16 | 银河与绿色极光可辨，紫色和帷幕细节不足 |
| 17 | 行星蓝色边缘清楚，向下观察时云带偏亮且有细碎噪声 |
| 05、07 | 车漆和玻璃保留连续天空反光，路口标线、树影可辨 |
| 08、09 | 办公窗反射随高度变化，店面玻璃后仍可见陈列和座椅 |

05、07、08、09 原有回读的 last_gpu_ms 依次为 27.110、26.480、29.309、29.097，首轮为 31.959、35.784、32.954、34.234。两组为不同实例的软件渲染单帧记录，不能推断独显耗时或稳态帧率。

## 修订与未验收项

修订版改变了散射增益、云密度与光照采样、浓雾边缘处理、极光、轨道投影阴影、灯具照明和西向镜头。独立静态审查确认独立都市圈路径、室内保护、恒星变换、测绘与飞行气候输入、灯具位置修正。独立复算核对 18 个预设、六向量偏移、131072 组打包值和 288 组相机判据。

第二轮脚本漏建截图目录，在第一个回读前退出，EXIT 陷阱停止了实例。因此修订版没有完成全量 CPU 重跑、四个 Vulkan CTest 或目视复核。两次授权实例均已使用。修复的自停脚本为 `build/colab-cache/run_weather_phase1_burst.sh`，`--check` 只在本机检查脚本和输出目录，已通过。未再次启动实例。保留首轮图片，不将其作为修订版截图。

本地 `git diff --check`、`python3 tools/validate_studio.py` 和 12 项 Studio Python 单测通过。可选的 `--codex --codex-roles` 联机探针未通过，当前客户端未信任项目配置，读不到三席上限。未更改信任设置。最终 `colab ls` 和 `colab sessions` 均报告无活动实例。
