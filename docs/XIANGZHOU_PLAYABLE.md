# 香洲早期可玩切片

```sh
cmake --preset release
cmake --build --preset release
./build/release/omg_runtime --settlement study-xiangzhou --play --home-state build/xiangzhou.home
```

仅 `--play` 启动新街区。无 `--play` 的香洲勘测与图集，以及显式指定地址或旧住宅的导览，保持原入口。街区以同一程序化勘测选出的沿海道路中心线为基准，局部场地整平，外围与勘测高程平滑衔接。建筑内部重用既有两级模型、权重与街区流式调度，不是对真实街道逐栋复刻。

| 按键 | 操作 |
|---|---|
| WASD / Shift | 行走 / 快走；上车后为油门、刹车或倒车、转向 |
| 方向键 / 按住左键拖动 | 转动视角 |
| E / F / 右键 | 使用门、任务物件或车辆 / 反锁 / 猫眼 |
| Space / V | 手刹 / 切换视角 |
| C | 角色定制，可单独以 `--character-creator` 进入 |
| Tab / `[` `]`、V（定制界面） | 切换 4 类参数页（脸型/五官/毛发肤色/体型穿搭）/ 切换机位（面部特写/半身/全身） |
| W/S、A/D、方向键/拖拽、滚轮（定制界面） | 选参数、改数值、左右旋转与上下平移、滚轮缩放 |
| R / Backspace / Enter（定制界面） | 随机 / 重置 / 确认保存 |
| J / H | 切换任务 / 显示键位 |

角色外貌（22 项捏脸与体型参数）、步行视角与三条任务进度写入独立、带校验的香洲存档（`OMG-XIANGZHOU-2`，使用 `--home-state` 指定；不兼容旧版 `OMG-XIANGZHOU-1`）。请使用新文件；不会覆盖旧勘测步行模式的存档。当前复活点固定在街边，不保存车辆和角色位置。临街车辆只可在本切片的现有道路范围内行驶。

可选 `--ai-effort low|medium|high|very_high|ultra`；默认 `high`。不使用另训权重。

离屏回读示例：

```sh
./build/release/omg_runtime --settlement study-xiangzhou --play \
  --headless --validation --xiangzhou-view quest --capture build/xiangzhou-quest.ppm
```

机位还可选 `creator`、`street`、`drive`、`aerial`。`audit` 是显式测试回放而非玩家模式。不把软件 Vulkan 的耗时当作独显帧率。
