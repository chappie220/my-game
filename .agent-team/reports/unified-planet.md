# OMG-UNIFIED-001 离屏验收

代码基线为 `bd4e13c`。实现由 studio-cto 负责。game、engine、tests 候选摘要为 `47dde542e4c8b1202127472dde1d8d5f8484835bbf7e0c96b402116dc80a45f8`，在未暂存的工作树用以下命令复算。

```bash
git ls-files -m -o --exclude-standard -- game engine tests | sort | xargs sha256sum | sha256sum
source build/charenv
cmake --build --preset release --target omg_runtime omg_planet_anchor_tests -j 1
ctest --preset release --no-tests=error --output-on-failure -R '^(planet\.unified_anchor|xiangzhou\.(survey_anchor|character|profile|quests|vehicles)|gltf_character|texture\.contract|Planet.*)$'
ctest --preset release --no-tests=error --output-on-failure -R '^runtime\.(planet_unified|xiangzhou|civilization)$'
```

- 在 Linux AArch64、GCC 15.2、预配置 release、llvmpipe Vulkan 1.4.354 上执行。44 项 CPU 和契约回归通过，新增水浸路网后单独复测锚点通过。日志见 `build/unified-units.log` 与 `build/unified-graphics.log`。
- test-engineer 独立检查 36 组 CLI 组合，其中 16 组通过场景解析并触发预设的输出路径冲突，20 组被预期的参数诊断拒绝。另有 7 项 PlanetFlight、2 项 UnifiedAnchor 和旧香洲测区测试通过。证据见 `build/unified-qa-{cli,units}-final.log`。
- independent-code-reviewer 复审通过。修正了同一 C 键重复处理、室内返回、早期起飞再次着陆、极区航向转换、天气角点、录制等待与退出保存问题。
- 默认世界发布聚落 `14891676709917541022`、测区 `17763821438421810622`、道路 `11219895538738104816`。三帧路线通过，街区帧含 105 个可见地形绘制。起飞高度 65 米，方向和航向日志与地面相同。创建器保存后以显式 GLB 重开，检查点从 1 升到 2，位置误差约 2.64 × 10⁻⁸ 米。四张 960×640 回读在 `build/unified-planet-previews/`，已逐张检查。离屏数据不代表独显或桌面帧率。
- 74 帧巡览初次超出单进程 150 秒限时。对离屏巡览取消不可捕获的加载帧绘制，保留瓦片上传和提交。原测试和时限未改，巡览复测运行循环约 112.6 秒（不含启动），完整 runtime.civilization 通过，用时 281.73 秒。不同并发负载下的观察值仅用于排查超时。
- 临时 SDL 事件夹具在同一离屏设备中执行 V、J、O、C、O、C、O、G，验证创建器禁止起飞、按键单次消费以及两次起降。统一入口 `--xiangzhou-view audit` 完成咖啡、车辆与办公室任务。见 `build/unified-input.log`、`build/unified-audit.log`。
- 另一组 SDL 夹具从咖啡馆内按 O 起飞，滚轮下降触发 45 米阈值，在原方向和航向回到同一街区。22 个就绪帧无验证错误，见 `build/unified-descent.log`。输入夹具仅用于本次检查，常设回归入口为 `runtime.planet_unified`。
- 首次组合运行在香洲用例中断。单独重跑 `runtime.xiangzhou` 六个视图全部通过，用时 140.43 秒，见 `build/unified-xiangzhou.log`。常设 `runtime.planet_unified` 用时 40.80 秒。离屏日志未检出 `VUID-` 或 `Validation Error`。
