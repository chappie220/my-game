# OMG-STREET-002 街道与过街验收

在 main 的既有未提交工作区上修改，基准提交前缀为 `af5a681`。固定候选按以下命令复算，不含文档、工作区原图和构建输出。

```bash
sha256sum engine/settlement/{roads.hpp,roads.cpp,road_design.hpp,pavement.cpp,paving_surface.hpp} game/settlement/{planet_roam.hpp,planet_roam.cpp,walkable_plan.cpp,walkable_plan.hpp,street_crossing.hpp,walkable_props.cpp,xiangzhou_site.hpp,xiangzhou_site.cpp} game/runtime/{core_street.cpp,walkable_view.cpp} shaders/material/mesh.frag tests/{city_roads.cpp,planet_roam.cpp} | sha256sum
```

## 实现与独立验收

- 实现由 studio-cto 负责。原图 07 的远端和 08 的蓝车后方出现路缘收窄，08 的两条停车线未接到中心与边线。旧断面在街段分界与路口分别变宽，标线又有两种退让距离。新方案见[设计决策](../DECISIONS.md)。
- test-engineer 通过独立 Python 数值检查复算双向车道标线、停车位与直通路缘。8、9.5、10、11、12、13.9 m 红线的条数分别为 6、7、8、9、9、9。对 360 个朝向抽查合计 109,080 个直行路缘与人行道点。初版虚线与黄实线相邻时连续段会延长到 14.85 m，已在黄实线外保留间隔。再测发现虚线分割点可能占用 2 cm 内的专用断面，已优先保留坡道和停车线切点。
- independent-code-reviewer 复核了小型网格的宽度继承、服务路标线、13.9 m 浮点常量、停车与续驶空间、路口与末端地块冲突。尚无实测样本覆盖后插入的服务支路恰好连接两条不同宽度的共线既有道路。

## 复测过程

首轮候选 `ecf6cbc4ecbd17b3b2cc983eb56bcd07a4916752008f21cb7a426f76fb57c62a` 在 14 项 CPU CTest 中通过 13 项。新增的车道横坐标检查错误地把测绘边方向当作街区正向，导致 `planet.roam` 失败。勘测确认道路 4531487666002263701 从局部 x = 98.488 m 延伸到 −48.673 m，两端相连路段的红线均为 13.9 m。独立运行 CityRoads、Envelope 和 CityLots 共 28 项通过。趁其余 CPU 测试运行时在同一 Colab 实例额外回读 07 和 08，发现停车线端部仍有半个线宽的台阶，警示带缺乏拼缝。脚本结束时已停止实例。

最终候选为 `ff304d2a7145d7a3d6b23d09831d8d5515c4ea51ce71f9aed782675c70f8bdac`，已核对工作区与 Colab 远端源码摘要。停车线现在覆盖黄线全宽和白边线外缘。警示带加入 30 cm 单元拼缝。测试按测绘方向与街区正向的点积确定横向符号，原 0.1 mm 容差不变。独立复算首轮 3,318 个顶点的最大误差约 0.0097 mm。对齐比较采用与切点排序相同的加法，避免浮点舍入对恰好 2 cm 的间距产生分歧。独立测试工程师复算 6,000 处中段过街位置的 12,000 个接点均通过，独立审查员对最终摘要的静态审查通过。

## 几何和资源量测

在第二次自停任务的 Colab 实例上，用 GCC 14 另行链接已构建的聚落库，运行 `build/straight/check_tee.py` 中的探针，见 `build/straight/tee.log`。固定东、北坐标 (174.12, −223.78) m，三臂各 50 m，支路宽 8 m，平面纵横坡为 0.017 和 −0.009。上述六档直通红线宽度各旋转 360 个角度，共 2,160 个丁字口。测量 58,320 个直通侧路缘底部顶点，对设计直线的最大偏差为 0.00001049 m。各档道路、路口与人行道三张网格的顶点和索引合计峰值介于 1,246,320 和 1,292,112 字节之间。此为生成数据量，未计容器空余容量、GPU 分配或驱动开销。材质沿用原有渲染批次与采样器，增加标线和警示带着色运算。未做实体 GPU 性能测试。

## 最终构建和回读

在两次自停任务中使用 `bash /root/code/my-game/build/colab-cache/run_street_fixtures_burst.sh`，保留退出清理。临时补跑 walkable.terrain、walkable.parcels、walkable.stream_lifecycle，第二轮将 CityLots 一并纳入。原脚本已逐字节还原。构建、CTest 与 Vulkan 回读都在 Colab 执行。宿主只用已有库抽取布局输入、检查着色器、做静态和数值核对及图像检查。

最终记录在 `build/straight/burst2.log`、`remote.txt` 和 `shader-tests.log`。8 核、50 GiB、GCC 14.2、Release、并发 8，272 步构建完成。GCC 在原有商店货架排序代码报告数组边界警告，本次未修改该代码。17 个 SPIR-V 通过 Vulkan 1.3 验证。14 项 CPU CTest、CityRoads 11 项、Envelope 6 项、CityLots 11 项、4 项 Vulkan 运行时 CTest 全部通过。复测覆盖当前选址的驾驶、入户、重启、步行、路缘设施和材质。

四个机位在 llvmpipe 上以 1280×720、`--validation` 回读。PNG 和同名日志在 `build/realistic-nature-previews/`，原图在 `build/straight/before/`。四份日志均未出现 Vulkan 验证错误、警告或 VUID。

- 07 的相机按实际前方路口定位。近、远侧各九条白条，直行边界连续，停车线两端覆盖相邻标线的全宽。支路的黄线在斜视下较细。
- 08 可见蓝车后方道路直通，双向停止线、黄实线、边线以及两端警示砖可辨。轮迹磨损较轻，单个凸点小于这一机位的像素。
- 09 的树池和路灯底座贴合铺装，未遮挡过街平台。当前街区发布 11 株行道树和 7 盏灯。
- 05 的驾驶回放到达 x = 115.04684 m，轮胎与路面接触，黄线有沥青颗粒。原有路线沿道路轴线测试连续支撑，车身跨在黄线上。此回放没有模拟按车道行驶。

两轮脚本都已自动停止。最终 `colab ls` 返回无活动会话。更换街段和 07 机位后，单帧软件渲染计时不适合作为同机位性能对照。

任务卡完成后，`python3 tools/validate_studio.py`、12 项 Studio 单元测试和 `git diff --check` 均通过。可选的 `--codex --codex-roles` 联机配置探测未通过。当前 CLI 未信任仓库，未加载项目级并发上限，实际读到空值。未更改用户信任设置。
