# OMG-WEATHER-003 统一行星天气三期验收

基准为 `6376fa70` 及天气二期工作区。第二轮源码摘要 `efd0a3ca4b362da12f0fbaf3a0df1169f2b7cdbc4a7c023644222cb4a5d61dcd` 由 `bash build/weather-check/hash.sh` 在本地和 Colab 各算一次，结果一致。音频 SHA256SUMS 自身摘要为 `ea2f1386c213d71405d9a340f91af9dd3df899e9b1c4c7bf1ca945e262d1a20d`。未改动 GEMINI.md，未提交、合并或推送。

## 实现和复核

- studio-cto 负责集成、车辆、CLI、HUD、模型烘焙与实际回读。environment-engineer 交付演替、存档和会话。rendering-engineer 交付反射、玻璃、车轮水雾和场景布局。audio-engineer 交付实时与离线声场。分工使用独立的 codex/phase3-weather、codex/phase3-visual、codex/phase3-audio 工作树。
- independent-code-reviewer 发现变化频率乘累计时间会瞬间排入多次雷声、起飞后音频残留、冰层错误依赖水膜、残余雨雪相态抢占等问题。改为积分周期和风程、离开地面后关闭音频、独立处理覆冰并按主导相态发射粒子。复审最终摘要通过。
- test-engineer 独立比对 11 条提示词、PCM 电平、CRC32、SHA-256、接缝和 ABI 偏移，复核轨道存档录音拒绝与演替参数优先级。独立频谱分析与互相关结果见下文。

## GPU 拟音

L4 分配返回 HTTP 503。清理确认空闲后改用 T4。一次实际推理成功生成全部 11 条 44.1 kHz 立体声录音，脚本和版本见 tools/generate_weather_foley.py、tools/bake_weather_colab.sh、assets/audio/weather/manifest.json。原始烘焙和日志在 build/weather3-check/bake 和 foley-t4.log。试听检出部分床声夹带语音、音乐或非预期雷声，已用本次录音各自的干净片段做确定性等功率重叠，并对车顶与电弧处理频带或包络。最终 7 条循环首尾差为 0 LSB。所有 11 条 WAV 和清单的 SHA-256 通过。复跑本地后处理摘要一致。模型检查点仅供非商业研究，详见 [TangoFlux 模型卡](https://huggingface.co/declare-lab/TangoFlux#license)。

## CPU High-RAM 验证

两轮均用 build/colab-cache/restore_omg_colab.sh 和自停脚本，运行副本在 build/weather3-check/run1.sh、run2.sh。每次退出调用 stop，随后 ls 和 sessions 均无活动实例。首轮发现反向制动在单次输入内跨过零速后又开始倒车。固定整次输入的制动意图后，增加极低速刹停与下一次输入倒车回归。第二轮同时细化车轮水雾、反射交点与雨刷展示相位。

第二轮为 8 vCPU、50 GiB、GCC 14.2 Release、Ninja，375/375 构建步骤完成。GCC 仍报告已有的 game/shop/store.cpp 排序数组边界警告。17 个模块通过 Vulkan 1.3 spirv-val。场景 ABI 15 共 4720 B，驾驶舱向量在 352 B，灯和灯体积从 368 B、1392 B 开始。测试和诊断原件在 build/verification/phase3.log、cpu.log、gpu.log 和 validation.log。

| CTest 范围 | 通过 |
|---|---:|
| env.atmosphere、env.weather_fx、env.weather_dynamics，内部共 23 项 GTest | 3/3 |
| 门声与天气音频、CityRoads、Envelope、planet.world_save | 33/33 |
| planet.roam、planet.unified_anchor、walkable、xiangzhou、texture.contract | 14/14 |
| runtime.planet_unified、runtime.xiangzhou、runtime.planet_unified_m2、runtime.texture_pbr | 4/4 |

合计 54/54 项指定及相关 CTest。Vulkan 验证错误和警告均为 0。没有运行全仓所有测试。12 m/s 常规制动距离依次为干地 6.26、湿地 7.75、积雪 9.80、黑冰 14.04 m。手刹依次为 5.11、6.44、8.33、12.47 m。

## 逐图检查

手动检查两轮的全部 1280×720 离屏回读。采用 Mesa llvmpipe（LLVM 20.1.2，API 1.4.318）。GPU 只用于音频推理。未验证独显图形、窗口键盘操作或物理声卡。单帧日志的 last_gpu_ms 在 33.03 至 39.17 ms 之间，包含软件渲染器的特性，不代表稳定游戏帧率。黑冰最坏每像素五条 SSR 光线。

| 图像 | 观察 |
|---|---|
| build/weather-previews/25_weather_freezing_rain.png | 路面反射的车灯、树梢和楼体边缘比二期平顺，仍受屏幕空间遮挡和远景采样限制 |
| build/weather-previews/28_weather_cockpit_rain_wiper.png | 23 km/h，双臂、清扫区、上缘挂水、车外斜雨与 WET / WIPER AUTO 同框 |
| build/weather-previews/29_weather_transition_post_rain_drying.png | 第 201 秒，主副虹、残雨和局部水洼可见。湿度存量 0.902，雨强 0.846 mm/h，处于转晴初期 |
| build/weather-previews/30_weather_wheel_spray.png | 四轮附近和车后有可见的雾滴与飞溅，车身遮挡正常 |
| build/realistic-nature-previews/08_buildings_facade_closeup.png | 立面、窗框、路口和街树无明显退化 |
| build/realistic-nature-previews/09_street_trees_lamps_closeup.png | 路灯、树冠与店面透视保持正常 |
| build/weather-previews/10_weather_clear_midday.png | 晴空无残云，日志 cloud 和 cirrus 均为 0 |

图 25 的倒影区 x∈[535,850)、y∈[490,700)，对 8 位 RGB 平均值计算水平二阶差分绝对值均值，二期 9.40，最终 4.63。图 08、09、10 对原有存图的平均通道绝对差为 0.023、0.021、0.652，未达到逐像素一致。对照在 build/weather3-check/before/。图 10 的原存图来自一期。

## 试听与频谱

三段均来自统一行星运行时的固定声学演示，48 kHz PCM16 立体声。两次独立构建输出逐字节相同。已复听混音，门开合、车顶与冰雹切换、阵风和砂砾均可辨认。车顶节奏偏机械，车内雨刷声相对较轻。脚本驱动声学输入，未录制实际玩家行程。

- build/weather-audio/01_outdoor_rainstorm_to_cafe_door_occlusion.wav，22 秒。开门相对关门的 4–12 kHz 功率高 24.47 dB，50–400 Hz 高 4.11 dB。独立 Welch 复算 3–10 kHz 与 70–500 Hz 之比提升 20.59 dB。独立互相关在第 696000 帧达到峰值，686 m 雷声在 12.5 秒触发、14.500 秒到达。另以 1372 m 实测混合音源的 4 秒延迟。
- build/weather-audio/02_cockpit_rain_wipers_and_hail.wav，14 秒。7 秒起加入短冰雹采样。
- build/weather-audio/03_gale_wind_and_sand_grit.wav，12 秒。5 秒后开始混入砂砾。

峰值分别为 −9.06、−4.44、−5.99 dBFS。三段都非静音且无削顶。运行 python3 tools/verify_weather_audio.py 可复核。使用与限制见 docs/ENVIRONMENT.md 和 docs/RENDERING.md。
