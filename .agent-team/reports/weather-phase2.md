# OMG-WEATHER-002 天气二期验证

基准为 `6376fa70` 和工作区内第一期修改。源码摘要按 `bash build/weather-check/hash.sh` 计算，覆盖 engine、game、shaders、tests、tools 的源码及根 CMakeLists.txt。没有提交、合并或推送。

## 分工和审查

- studio-cto 负责集成、玻璃、光学、天气时钟、场景接口、城市灯光和 Colab 验收脚本。
- rendering-engineer 在 codex/weather2-fx 工作树交付降水、闪电、遮蔽与测试。shader-material-artist 在 codex/weather2-surface 交付沉积、反射、植被及阴影风摆。
- independent-code-reviewer 在首版审查中发现图元顺序、零频率闪电、近距离店面照明和降雨消光四项问题。修复后于 `905b0091d40256554ba4a5cb24558262641e07ea9c7c8f887995ffe7318a16f0` 完成复审。
- test-engineer 在该快照上独立复算天气门限、主副虹角度、ABI 和遮蔽。六个低能见度预设在白天均触发照明。主虹 RGB 峰值依次为 42.13°、41.31°、40.54°，副虹为 50.96°、52.04°、53.05°。在 0 和 3.75 s 分别抽查飞沙、冻雨和暴雪，未发现建筑包络内实例。该检查独立于 CTest。

## 验证环境

本机仅做轻量脚本、着色器、语法及静态核对。远端脚本位于 `build/colab-cache/run_weather_phase2_burst.sh`，构建、测试和图形回读在 Colab 执行，退出钩子停止 omg-build。图像基准保存在 `build/weather2-check/before/`。未做独显、窗口或实时帧率验收。

## 迭代

首轮 `905b0091` 通过 GCC 14.2 Release 全目标构建和 17 个 Vulkan 1.3 着色器校验。两项环境 CTest、17 项聚落 GTest、14 项 CPU 回归与四项 Vulkan 运行时测试全部通过。首轮输出位于 `build/weather2-check/first/`。逐张检查发现首个闪电落点被右侧建筑遮住，云内闪光过强，降水片元判断受透视插值误差影响，近处雹粒偏大。首轮不作为画面验收结论。

修订版调整雷暴云底亮度、光程和测绘坐标中的放电位置，缩小雹粒，按整数识别天气材质并增强门厅细节。补充投影用例与太阳时固定的四帧大风对照。准备连续帧步骤时改写了正在执行的脚本，导致一次环境恢复后提前退出。退出钩子正常停机，该次未开始构建，日志见 `build/weather2-check/interrupted-setup.log`。随后以固定脚本副本重新执行。

修订版摘要为 `9516e6586c5ba47b866124552e66c5618f97b6f9df517f16be1fcadfc8f58c31`。independent-code-reviewer 复核了风暴、玻璃、降水、投影与随机数顺序。test-engineer 以 2,888 个模拟视点复算首个闪电，128 个主干起点均在画面范围内，其中至少 95 个位于上次回读的开阔天空区域。独立复算另覆盖双虹、18 个预设、测绘变换、ABI 和脚本筛选。

## 最终结果

远端与本地摘要一致。Colab 8 核、50 GiB、Ubuntu、GCC 14.2、Release、Ninja 并发 8，启用 OMG_GRAPHICS_TESTS。软件 Vulkan 适配器为 Mesa llvmpipe（LLVM 20.1.2，API 1.4.318）。全部目标构建成功。构建过程保留已有的 shop/store.cpp 货架排序 GCC 数组边界警告。着色器 ABI 14 的 Uniforms 为 4704 B，灯和灯光体积从 352、1376 B 开始，17 个 SPIR-V 模块逐个通过 Vulkan 1.3 校验。

- `env.atmosphere` 10 个用例与 `env.weather_fx` 4 个用例通过。新测试覆盖十八种天气、确定性、闪电同步和投影、街区与已变换测绘建筑的完整图元排除。
- `CityRoads.*:Envelope.*` 17 项通过。`planet.roam`、`planet.unified_anchor`、`walkable.*`、`xiangzhou.*`、`texture.contract` 共 14 项通过。
- `runtime.planet_unified`、`runtime.planet_unified_m2`、`runtime.xiangzhou`、`runtime.texture_pbr` 均通过。限定范围以外的全仓 CTest 未重跑。
- `build/verification/` 保存 phase2.log、cpu.log、gpu.log、validation.log 与源码摘要。14 个 1280×720 回读日志均确认开启核心与同步验证。预览、风摆对照和回归日志未发现验证错误、警告或 VUID。退出钩子回报 Session terminated，本地 ls 和服务端 sessions 均无活动实例。

## 逐图检查

图 08、09 在 `build/realistic-nature-previews/`，其余在 `build/weather-previews/`。

| 图 | 观察 |
|---|---|
| 08、09 | 日间立面、树池、灯具和玻璃仍可辨认，日间窗框保留明暗对比。 |
| 12 | 晚霞反射回到玻璃上，能区分顶灯、墙面、门厅与货架，低空点状噪声减弱，屋脊上方仍有轻微条纹。 |
| 13 | 亮窗有天花、转角与局部顶灯，入口有纵深，暗窗保留深蓝色，背光砖墙偏暗。 |
| 18、19 | 有斜雨、亮灯与水洼倒影。雷暴有可见的分叉主干和云内增亮，雨丝断点较首轮减少。 |
| 20、21 | 路面和树冠覆雪，暴雪中飞雪倾斜且远景能见度明显降低。街面机位无法全面检查高处屋顶。 |
| 22、23 | 可见分面雹粒和路面小冰粒，近处雹粒仍有几何棱角。晨霜集中在绿地、树冠边缘与路缘。 |
| 24 | 对照 `build/verification/gale-motion.png`，右侧树冠摆动，树根未见离开树池。固定日照四帧中首尾树冠选区约 54% 像素亮度变化，树池选区约 9%。市场近景载入时仍可见外壳切换。 |
| 25 | 路面和人行道显示深色镜面覆冰。树木与建筑轮廓的屏幕空间反射有锯齿和局部断裂。 |
| 26 | 下午太阳雨中两条彩虹可见，副虹较淡、色序相反。按最终列表用 26 编号，24 为大风。 |
| 27 | 日志确认从门进入咖啡馆，室内编号 201。透窗能看到街道斜雨，桌椅、室内地板、窗框和顶棚未见雨滴。 |

## 性能边界

同机位跨轮单帧 CSV 的 run 行墙钟时间（毫秒），08 从 1479 到 1563，09 从 1801 到 1361，12 从 2735 到 11092，13 从 1452 到 1627。12 在本轮首先回读，存在显著首帧成本。18、19、20、21 分别为 1950、2289、2022、2013。四帧大风最后一次 GPU 计时约 2345 ms。单帧读数可能对应先前的上传帧，包含首次流水线构建及流送影响。不同实例的单帧数据不能分离着色成本或推算硬件帧率。未验证独显实时性能，也未把这组离屏图评为照片级成片。
