# OMG-DIFF-001 验收记录

基线 `af5a681`。未提交候选的代码、构建、测试、着色器和二进制资产摘要为 `3834717dfd9bfa6b24b0aae3778fb7acb9631b234bf274e683a27efb78674c11`。以下命令在本次工作区复算，另检查旧实现 `engine/hillside/model/dit.cpp` 已删除。

```bash
(git diff --name-only --diff-filter=AM; git ls-files --others --exclude-standard) |
  grep -E '^(engine|game|tests|tools|shaders)/|^assets/(terrain|nature)/.*bin$|^CMakeLists.txt$' |
  sort | xargs sha256sum | sha256sum
source build/charenv
cmake --build build/release -j2 --target omg_runtime omg_hillside_dit_tests omg_ai_effort_tests omg_commercial_tests omg_planet_tests omg_settlement_tests omg_planet_anchor_tests omg_planet_roam_tests omg_world_save_tests omg_diffusion_nature_tests omg_diffusion_terrain_tests
ctest --test-dir build/release --no-tests=error -V -R '^(Planet|planet\.|diffusion\.|hillside\.golden|highrise\.(commercial|golden)|layout\.ai_effort)'
ctest --test-dir build/release --no-tests=error -V -R '^runtime\.(planet(_unified(_m2)?)?|environment)$'
```

## 人员与构建

- studio-cto 在主工作区负责推理核心、训练算法、运行时、集成与离屏验收。terrain-climate-engineer 在 `codex/omg-diff-terrain` 负责侵蚀数据、地形投影和用例。environment-engineer 在 `codex/omg-diff-nature` 负责演替数据、生态投影、植被和用例。通过文件快照集成，未合并分支。
- Alpine AArch64、GCC 15.2、CMake 和 Ninja。已有 release 缓存采用 `-O0 -DNDEBUG`，推理库单独使用 `-O3 -ffp-contract=off -fno-fast-math`。训练器在 `build/diff-train` 另行配置 Release，全程 C++23、`-O3`。首次新配置未找到 Vulkan 开发链接名，按已有缓存指定本机 `libvulkan.so.1`。初次并行构建使用了增补地形目标前的构建图，重配后完成链接。最终构建启用警告转错误，运行 glslc、spirv-val 与 ABI 检查。见 `build/diff-gate.log`。
- [地形训练](../../assets/terrain/README.md)和[生态训练](../../assets/nature/README.md)各重复两次。日志分别见 `build/{terrain,nature}-{train,repeat}.log`，日志及四个二进制文件完全复现。额外用中心差分抽查每个网络 20 个张量各一个分量，最大绝对误差分别为 0.000142395 和 0.000104852，见 `build/diff-gradients.log`。

## 独立测试与审查

test-engineer 实跑 47 项 CPU CTest 全部通过。包含 36 项 Planet 开头的用例、3 项统一世界用例、6 项旧 DiT 用例及 2 项新生成器套件。一次外部中断后从计算量测试恢复，最后两次改动按可执行文件 SHA-256 确认影响并复测。逐项来源见 `build/diff-qa-summary.log`，原始记录见 `build/diff-qa-{cpu,cpu-resume,final,gate}.log`。住宅、商业的 8 份新旧精度轨迹全部匹配 13 个状态及终点摘要，160 处最大绝对误差均为零，见 `build/diff-qa-legacy-check.log`。两个新套件共 14 项 GTest，含 64 槽、全轨迹、分配探针、线程重放、测区避让和混合细节接地。16 个温和斑块的 269 个实例未检出占地冲突。

independent-code-reviewer 对最终摘要复审通过。已修复旧交叉编译路径、立方球坡向、测区交替时的新旧地面预留、评分 NaN、移后模型、积分循环重复校验、生态缓存整批淘汰和门廊灯材质标识冲突。按小时的生态刷新仍为同步等待。未作独显、桌面和跨工具链验收。宿主缺少 ASan 和 TSan 运行库。

## Vulkan 离屏验收

`build/diff-gpu.log` 记录了 `runtime.planet_unified`、`runtime.planet_unified_m2`、`runtime.environment` 依次通过，用时 48.06、180.13、93.45 秒。首轮运行最后一项时进程收到终止信号，保留部分回放记录并单独重跑。统一会话覆盖起降切换、测区驾驶、室内气候、同一世界槽重启和恢复。

[复现命令](../../docs/DIFFUSION_WORLD.md)使用 llvmpipe LLVM 22.1.3，Vulkan API 1.4.354，开启核心和同步验证。最终回读及日志位于 `build/diffusion-planet-previews/`。4 个 960×640 PNG 逐个解压与 P6 像素比对一致，日志中验证错误和 VUID 均为零。

1. `01_diffusion_mountain_ridge.png` 沿积雪山脊俯视切谷，能辨认阴坡、坡折和裸露层理。
2. `02_diffusion_canyon_valley.png` 谷底、两岸和台地连续，坡面可见层带。远处地貌仍偏圆滑。
3. `03_diffusion_forest_nature.png` 已目视确认近处倒木、灌木和草蕨，左侧石块及两种树冠。视锥内有 271 棵冠层树、248 棵次生树、8 丛灌木、8 丛草蕨、3 块苔石和 3 根倒木。树叶仍显多面体风格。
4. `04_unified_planet_play_horizon.png` 实测街道通向远景，路面未见自然物穿入。视锥内有 61 棵冠层树与 56 棵次生树，建筑和城市行道树遮挡了部分地平线。视锥计数不等于最终可见像素数。

`runtime.planet` 单独重跑通过，耗时 82.50 秒，见 `build/diff-planet-retry.log`。覆盖全球与十亿米平移对照、接缝与调试视图、32 帧步行 6.2 米、70 帧跨面。四项通过的 CTest 共记录 18 次验证层启动，另有 4 次最终截图，均无 Validation Error 或 VUID。未把中断的部分运行计入通过次数。

## 成本观察

在同一台机器上串行比较原基线可执行文件与最终可执行文件，使用同一份最终着色器和 `--headless --planet --terrain-only --site mountain --frames 3 --validation`。两次均生成 390 块，驻留 384 块。瓦片累计生成时间从 3,372.75 ms 增至 3,832.86 ms，整组发布延迟从 2,005.71 ms 增至 2,259.48 ms。见 `build/diff-measure-{baseline-diff,omg_runtime}.csv`。每组只运行一次，累计生成时间为工作线程耗时之和。

High 档 `--terrain-only --site forest --environment 30 --paused` 使用 5 帧。装载阶段之后，首次提交林地的运行帧为 1,958.62 ms，随后四帧为 396.385 至 415.680 ms，后四帧 GPU 计时为 389.699 至 409.340 ms。见 `build/diff-steady.csv`。首次提交包含同步等待斑块、网格上传和软件绘制。此处的实测包含未优化的部分应用代码，不能外推到独立显卡或常规发行构建。
