# 行星运行时

以种子 74821、行星 1、半径 6371000 米、生成器和拓扑版本 1 为回归配置。运行时通过同一球面场生成高空和近地网格。固定地点坐标见 game/runtime/planet_session.cpp，改变种子后地貌随之改变。

![整体视图](images/planet-globe.png)

## 运行与排查

```bash
cmake --preset release
cmake --build --preset release
build/release/omg_runtime --planet --site mountain --world-state build/expedition
build/release/omg_runtime --headless --planet --site edge --validation --frames 4 --tile-log build/map.csv --capture build/edge.ppm
python3 tools/planet_map.py build/map.csv build/map.svg
build/release/omg_runtime --headless --planet --route walk --frames 150 --planet-stats build/walk.csv
```

使用 WASD 移动，按住左键水平拖动转向，上下键改变俯仰，滚轮改变离地高度。Tab 切换分级着色与边线。SVG 用鼠标悬浮查看块地址、缝合掩码、优先级、误差和校验值。map.csv 按激活代次保存整组地块，map.csv.events.csv 记录候选状态变化。首组为六个根，完整视图就绪后才开始计帧与截图。可加 --far-origin 检查平移十亿米量级的全局原点。

| 参数 | 可选值 |
|---|---|
| --site | globe、equator、high、aurora、north、south、edge、corner、mountain、canyon、plateau、plain、coast、walk、ridge、gorge、forest |
| --route | fixed 为自由控制，walk、fast、turn、down、up、cross、churn 为固定测试轨迹 |

![跨面地形](images/planet-edge.png)

## 近地生成

[地形与生态条件流匹配](DIFFUSION_WORLD.md)描述了共享推理、训练复现与实例数统计。11 级及更细的陆地瓦片叠加模型预测的微地貌，所有边缘保留物理骨架。自然物按 19 级地址推理，再投射到当前不同层级的拼接三角形。普通行星入口与街区步行入口使用同一个任务池和世界定义。

## 从采样到接触

1. [球面方案比较](PLANET_TOPOLOGY.md)确定等角立方球。[坐标与 LOD](PLANET_COORDINATES.md)定义整数地址和双精度转换。相机从 Scene 取镜头参数，脚下优先细分。
2. [地貌和碰撞](TERRAIN.md)从全局方向采样板块、地形、材质与法线，保证同一空间位置无需加载邻居即可重建。相邻叶最多差一级，细边移除多余中点。
3. [流送器](PLANET_STREAMING.md)通过资源目录分派工作。地形网格和物理数据随整组提交一起激活。旧覆盖可能暂时偏粗。此版本没有连续高度形变，换级仍可能看到跳变。
4. 地面状态下，角色实体以径向射线命中点为脚底。移动目标需要至少 18 级地块，几何法线与径向点积大于 0.60 且水权重低于 0.5。角色位置由地形接触决定。当前没有胶囊体、动态物体解算和游泳。高空观察仅为调试。
5. [渲染路径](RENDERING.md)使用同一组索引和相机相对位置。详见[实测数据](PERFORMANCE.md)与[验收记录](../.agent-team/reports/phase4.md)。

![山地块边和层级](images/planet-debug.png)

## 持久化边界

--world-state 指定单写者检查点前缀，父目录须存在。正常结束时轮换 .0 与 .1 两槽。位置方向、规范切线基下的航向、离地高度、修订号和最多 65536 个 19 级块的进入次数写入 OMG-P4-1。俯仰和缓存不保存。文件在同目录临时写入，刷盘后改名并同步目录。校验失败回退有效槽，定义或格式冲突、旧修订写入和双槽损坏显式失败。加载时已保存位置覆盖 --site。脚本轨迹拒绝写档。

当前保存的是探测会话。地形从种子重建。玩家修改层、旧版本迁移、多写者并发仍待实现。位级复现范围限定为同一构建和数学库。

## 动态环境

[Phase 5 环境模拟](ENVIRONMENT.md)在固定分辨率上读取本页的可再生地表，耦合天气、流域、土壤、植物和室内。`--planet` 与 `--planet --play` 共用环境时钟、太阳、月亮和天气快照。`--environment 30` 指定预演 30 个环境小时。`--environment-log` 保存环境时钟和外部事件，与探测位置检查点分离。

### 第一期日月和天气

`--hour` 接受 0 到 24 的当地太阳时，24 与 0 等价。运行时根据初始站点经度，将环境时钟向前推进到该时刻，之后继续按模拟倍率运行。太阳方向沿用行星倾角、自转与公转模型。`moonlight` 把 29.530588 天的朔望周期叠加到太阳黄经，以春分点为降交点，轨道相对黄道倾斜 5.145°。初始相位为 0.24 周，亮面比例由日月方向夹角计算。模型采用圆轨道，未求解轨道进动、月面视差或食相。

`--weather auto` 是默认设置。每个环境小时，`World` 更新气温、地表温度、相对湿度、气压、云量、降水与风。渲染帧从相机所在气候格读取最近发布的状态，以当前太阳高度参与霜冻判定。分区与地形 LOD 无关。指定预设时，`weatherPreset` 替换这次观测，保留当地盛行风方向，按海拔和温度折算气压，未改写模拟水量、热量或存档。预设用于复现场景，不能据此推断当地气候中每种天气的发生频率。

| 天气 | `--weather` 取值 | 自动判定与单位 |
|---|---|---|
| 晴空、阴天 | `clear`、`overcast` | 普通无降水天气按云量 0.03 区分。零星云到阴天共用后一类，保留实测云量。晴天预设的低云和卷云均为零 |
| 小雨、中雨、大雨、暴雨、大暴雨 | `light-rain`、`moderate-rain`、`heavy-rain`、`rainstorm`、`extreme-rainstorm` | 一小时液态水当量以 2.5、7.5、20、50 mm/h 分级 |
| 雷阵雨、冰雹 | `thunderstorm`、`hail` | 以地气温差、降水和风速估计对流。强对流可产生闪电，冰雹时按水当量将降水分为 55% 雹和 45% 雨 |
| 小雪、中雪、大雪、暴雪 | `light-snow`、`moderate-snow`、`heavy-snow`、`blizzard` | 零下降水以 0.5、1.5 mm/h 分级，大雪且风速达到 15 m/s 时判为暴雪 |
| 冻雨、霜冻 | `freezing-rain`、`frost` | 自动冻雨以 0 至 3 °C 的空气覆盖零下地表近似浅暖层，预设直接给出过冷雨滴条件。霜冻要求弱风、低太阳高度和地表达到霜点 |
| 大风、大雾、沙尘暴 | `gale`、`fog`、`sandstorm` | 无降水时风速达到 17 m/s 判为大风。弱风且湿度至少 93% 可起雾。干燥、未冻结的富沙陆地风速达到 13 m/s 时优先判沙尘暴 |

这些分级是游戏内单层气柱的诊断近似。快照按降水相态和气溶胶累加消光，以 2% 对比度阈值计算能见距离。极光潜势来自纬度，运行时按聚落位置补入光污染强度。双层云、日月和空中透视见[渲染说明](RENDERING.md)。湿润、雪、霜、雹和覆冰是目标值，独立于水文模块的实际水雪库存。第一期没有新增三维雨雪粒子、地表累积动力学或车辆抓地力变化。

可按以下命令在无窗口模式下取得同一街景或高纬天空的首个就绪帧。

```bash
build/release/omg_runtime --headless --planet --play --xiangzhou-view sky --weather clear --hour 13 --frames 1 --capture build/noon.ppm
build/release/omg_runtime --headless --planet --play --xiangzhou-view sky --weather light-rain --hour 17.8 --frames 1 --capture build/sunset.ppm
build/release/omg_runtime --headless --planet --site aurora --weather clear --hour 22 --frames 1 --capture build/aurora.ppm
```

## 地表聚落

[多区域行星场景](MULTI_REGION.md)默认显示聚落代理和区域道路，`--terrain-only` 可关闭。 [Phase 6 聚落](SETTLEMENT.md)可选择固定测试方向，也可使用[全球规划](CIVILIZATION.md)提供的聚落中心，局部东、北坐标按行星半径映射到球面采样方向。高度使用径向海拔，平面网格与行星 LOD 网格各自三角化。聚落视图使用局部渲染和测区碰撞。两个模式之间尚未实现玩家连续步行切换。
