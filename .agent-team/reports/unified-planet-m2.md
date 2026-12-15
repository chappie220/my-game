# OMG-UNIFIED-002 验收记录

基线为 `bd4e13c` 和工作区已有的里程碑一。候选代码与测试摘要为 `9786fca08e8e1406d67aa6878ce930301ffc847db104138aa40c8b6242932ab9`，可在本次未提交工作区运行下列命令核对。

```bash
(git diff --name-only; git ls-files --others --exclude-standard) | grep -E '^(game|engine|tests)/' | sort | xargs sha256sum | sha256sum
source build/charenv
cmake --build --preset release
ctest --preset release --no-tests=error --output-on-failure -R '^(planet\.(unified_anchor|roam|world_save)|xiangzhou\..*|gltf_character|texture\.contract|Home(State|Slot|Air|Doors).*|Indoor.*|Door(Synthesis|Mixer|Playback)\..*)$'
ctest --preset release --no-tests=error --output-on-failure -R '^runtime\.(planet_unified(_m2)?|xiangzhou|civilization|graphics)$'
```

## 职责与独立验收

- `studio-cto` 负责会话、CLI、绘制、气候、交互与集成。三个并行工作区分别负责单槽协议和单元测试、测区道路和碰撞、楼宇运动和门事件。
- `test-engineer` 独立执行 40 项 CPU 与契约测试，全部通过，另有 25 组 CLI 拒绝用例通过。首次回归失败的七个开门用例使用了编译过程中修改头文件前的对象布局。重新编译 `door_controls.cpp`、`home_tour.cpp` 后重跑整个集合。见 `build/m2-qa-units-abi.log` 和 `build/m2-qa-cli-abi.log`。预设中的住宅存档与空气用例分别命名为 HomeSlot、HomeAir。
- `independent-code-reviewer` 复核通过。已修复重复校验、恢复时重复计入访问、测区前庭绕开车辆碰撞、起飞视场变化及远处核心建筑提前消失等问题。复核包括反向深度的材质选择和驾驶姿态。
- 补测门声合成、混音和播放共 9 项，通过 SDL 虚拟音频和设备不可用路径。记录见 `build/m2-synthesis.log` 与 `build/m2-audio.log`。

## 运行与画面

- `runtime.planet_unified_m2` 在 llvmpipe Vulkan 1.4.354 上运行 183.81 秒，六次启动均启用验证层。测区 `17763821438421810622` 共 138 条道路，保留 146 栋中 144 栋，另两栋与新地块相交。地面和 65 米空中使用相同布局。驾驶穿过路口到达街道坐标 (115.024, 7.639)，速度约 8.32 m/s。单元测试另核对步行到达、车辆所在的下一条边、独立的分离轴判定和离路拒绝。
- 实测住宅 `107441692534524589` 共 6 层、24 个空气区。室内 CO₂ 从 414.69 ppm 变为 423.50 ppm，进程重启后以 `--no-hud` 保持相同空气状态。飞行、驾驶与住宅三组保存后重启核对代次、时间、任务、外观、位置及控制器。另以 400×256 离屏运行核心咖啡馆和街道的两次存取，核对全部字段，浮点姿态允许 1e-10 舍入误差。见 `build/m2-gpu.log` 和 `build/m2-restart.log`。
- 已逐张目视检查 `build/unified-planet-m2-previews/` 下 4 张 960×640 PNG。根据首轮画面调整起始朝向和驾驶座头部净空。首次起飞的室内材质与反向深度不兼容，现以同一网格、标准材质绘制空中建筑和车窗。空中玻璃不透明。路口支承近似车道并集，未测试独显、实体音响、桌面输入和真实断电。
- 新回放及原有 `runtime.planet_unified`、`runtime.xiangzhou`、`runtime.civilization`、`runtime.graphics` 全部通过，原有四项分别为 36.95、152.81、255.23、30.01 秒。巡览的 74 帧保留原有时限，运行均值 1388.214 ms。见 `build/m2-regress.log` 和 `build/release/civilization-captures/journey.log`。最终验证日志中没有 `VUID-` 或 `Validation Error`。
- 对应一代三帧测试的工作区既有记录约 40.8 秒，本次 36.95 秒。执行负载和测区选址不同，仅作回归观察。当前街区持有测区的私有整坡副本及建筑网格，未测大规模聚落峰值、物理显卡或正式性能基准。
- `python3 tools/validate_studio.py` 和 12 项 Studio 单元测试通过。额外的 `--codex --codex-roles` 动态发现受宿主未信任工作区、禁用本地配置影响，未通过。未改变信任设置。
