# 从街道走进房间

[构建 Release](../README.md#cachyos-构建与运行) 后，`--play` 会在局部测区选择一栋有可用平面的建筑，把玩家放在街边。默认种子为 74821，场景为 `plain`，起始地方太阳时为 15.75。下面的命令将住宅门推至 40°，在黄昏回读一帧。整个过程无需显示器或音频设备。

```sh
build/release/omg_runtime --headless --play --frames 1 --route ajar \
  --building 16419026036488439445 --size 1440x900 --hour 18.35 \
  --no-hud --capture build/entrance.ppm
```

![门扇与灯光实机回读](images/interiors/entry.png)

## 手动走访

玩家可以用 `build/release/omg_runtime --play --home-state build/neighborhood.home` 启动交互会话。再次用同一条命令启动可恢复位置、时间、门窗、照明和房间空气。自动检查、录像和性能测量请一直使用 `--headless`。

| 操作 | 效果 |
| --- | --- |
| WASD、Shift | 步行、快跑。按住鼠标左键拖动或用方向键转头 |
| E | 操作准星指向的门窗，或在室外按通电门铃。对准敞开的门洞也能关门 |
| 滚轮 | 每格增减 10°，可将门停在 0° 到 90° 之间。再次按 E 可合上半开的门 |
| F | 在门厅内面向关严的入户门，距离不超过 1.55 m 时反锁或解锁 |
| 按住鼠标右键 | 在住宅门内侧靠近并看向猫眼。松开回到原位 |
| L | 切换当前房间的灯。建筑必须已获得电力服务 |
| Tab、[、] | 检查附近建筑的楼层剖面、下层、上层。剖视时用滚轮缩放，Tab 返回 |
| H、F2 | 切换操作说明、隐藏或显示提示 |
| F5 | 写入启动时指定的 `--home-state`。正常结束也会写入，未指定路径时会话仅在内存中保留 |

走近门时先看准星下方的操作提示。带铃铛标记的按键会向内移动 6 mm，周围的光圈固定在面板上，断电时熄灭。门牌上的四位数字保留前导零，楼层号牌使用两位数字。

开门前把手会下压，斜舌缩回后门扇才绕合页转动。站在开启路径上会挡住门，退开后它会继续打开。关门碰到身体时门会退回全开。反锁后用 E 或滚轮尝试开门，只会使把手晃动。先用 F 退回锁舌，再按 E 开门。外侧目前没有钥匙开锁、房屋产权或住户应门逻辑。

住宅和公寓入口有猫眼。关好门，站在门内约半米处，对准约 1.56 m 高的镜片。贴近时视野收暗，再显示门外当前光照下的广角街景。玩家的脚和房间占用留在门内。玻璃店门可以直接向外看。

## 指定地址和路线

`--building` 取建筑的完整十进制 ID，入口号牌只显示末四位。加载已有存档时恢复玩家保存的姿势。命令行 `--cutaway N` 从 1 开始，检查所选楼栋的第 N 层。用 Tab 临时检查时才按距离选楼。

在默认的 `plain`、一环、种子 74821 下，将开头命令的 `--building` 换成下表中的 ID 即可检查不同入口。用 `--route entrance` 查看关门状态，用 `--route hardware` 靠近把手。这些地址随地块和用途生成。换测区或种子后需重新取 ID。

| 门牌 | `--building` | 可观察的细节 |
| --- | --- | --- |
| 9445 | `16419026036488439445` | 三块芯板、对称木纹、猫眼 |
| 0430 | `1972274169496020430` | 六块漆面芯板、门牌前导零 |
| 9838 | `9523210320405049838` | 九道横板、V 形接缝与金属嵌条 |
| 8691 | `6420633451704098691` | 商铺木框、上部放射窗棂和大玻璃 |
| 3039 | `13751290022074463039` | 办公楼分段玻璃和横档 |
| 4827 | `16647127773330804827` | 公共建筑竖向窗棂和底部护板 |

以下命令均离屏运行。

```sh
# 看商铺的玻璃门和日落后的门廊照明
build/release/omg_runtime --headless --play --frames 1 --hour 18.35 \
  --building 6420633451704098691 --route entrance --no-hud --capture build/shop.ppm

# 把同一扇玻璃门推开 40°，走到街对面，沿街走远再回来进屋
build/release/omg_runtime --headless --play --frames 41 --hour 18.35 \
  --building 6420633451704098691 --route frontage --no-hud --validation \
  --capture-sequence "$(mktemp -d build/frontage-XXXXXX)/frames"

# 在沿海样区检查首层窗旁窄柱上的 8776 号牌和壁灯
build/release/omg_runtime --headless --play --frames 1 --settlement coast \
  --rings 3 --building 1900499781451168776 --hour 18.35 --route entrance \
  --size 1001x661 --no-hud --capture build/coast.ppm

# 在坡地从街道进屋，再回到出发点
build/release/omg_runtime --headless --play --frames 1 --settlement mountain \
  --rings 2 --building 15366772716325544494 --route home --validation

# 读出指定住宅的二层剖面
build/release/omg_runtime --headless --play --frames 1 --cutaway 2 \
  --building 16419026036488439445 --capture build/floor2.ppm

# 在香洲参数生成的局部测区选一栋可进入的楼
build/release/omg_runtime --headless --play --frames 1 \
  --settlement study-xiangzhou --route doorstep --capture build/hall.ppm

# 同一测区的 3450 号，沿街入户、走上二层、下楼回到街边
build/release/omg_runtime --headless --play --frames 1 --settlement study-xiangzhou \
  --building 13056247017490173450 --hour 16.25 --route home --validation
```

使用 `--play` 或 `--city-view walk`。局部场景可用 `plain`、`valley`、`coast`、`bay`、`irregular`、`hills`、`mountain`、`flood`、`cold`。也支持具有可建地块的研究样区和全球规划的局部中心。测区可能没有选址或可走建筑。都市圈的 `metro-*` 视图、`--district`、调试图层与 `--world-state` 另有入口，见[都市圈](METROPOLITAN.md)。不同地区的风格沿用生成建筑的用途、设计种子和材料。

| `--route` | 路线终点或动作 |
| --- | --- |
| `fixed` | 默认值。正常输入或从存档恢复，可与 `--paused` 一起检查静态画面 |
| `entrance`、`hardware`、`ajar` | 观察闭合入口、靠近五金、开到 40° |
| `door`、`foyer` | 从街上开门、进厅、关门，分别回望大门或看向厅内 |
| `thumbturn`、`locked` | 走到内侧旋钮前、将门反锁 |
| `peephole` | 在住宅内通过猫眼看街道。读档后回到镜片前 |
| `doorstep` | 有电时按铃，开到 30°，退一步再推开，进门后关门、反锁、试把手、解锁，有猫眼时再看门外 |
| `frontage` | 留门 40°，沿对侧人行道走到距外墙至少 27 m，再回到同一入口，推到 90°、进门并关门 |
| `living`、`lights-out`、`window` | 进入首层房间、关灯、走到可开街窗前通风，后两项分别需要电力和可达窗扇 |
| `bedroom-door`、`upstairs` | 上楼观察房门、进入二层房间，均需要楼梯 |
| `home` | 进首层房间，有楼梯时上楼，最后回到街上并关门 |

预设路线驱动与手动游玩相同的固定步进、碰撞检测与操作选择。除 `fixed` 外需指定 `--frames`，不能同时指定剖视、暂停、改变时间倍率或复用已有存档。只需终点时用 `--frames 1`，仍会执行全部模拟步。观察全过程时将帧数增加，控制台的 `sequence_ticks` 给出 60 Hz 模拟步数。

`frontage` 按当前地块接入的道路寻找直线段。路口、急弯或对面建筑太近时，可能没有连续的远眺位置，程序会提示 `no long straight frontage at this address`。这时仍可用 `doorstep` 检查门本身。复测远近切换时要保留多个中间帧，单帧回放不会绘制途中经过的街景。上面的商铺在第 15 帧（从 0 开始）同时出现远近两套几何，在第 20 帧已越过室内卸载距离。

### 香洲样区的两条路线

3450 号可以入户和上楼，正对面的路段较短。要检查沿街走远后门是否还开着，请去同一测区的 2478 号。下面是这栋八层楼的实机读回。上排为日间，下排为黄昏，按同一条路线在相同步数取帧。建筑和门牌由样区参数生成。

![香洲测区 2478 号，两次从门前沿街走远再返回](images/interiors/xiangzhou.png)

从左至右是开门 40°、走到对面、沿街折返、回到门前、入内关门。折返点距楼约 27.10 m，树遮住门口，近景已卸载。回程距楼约 4.81 m 时仍能看到原来半开的门。门厅内的灯在两次回放中都开着，门外的廊灯随日落逐渐点亮。

复现时使用上方的 `frontage` 命令。加上 `--settlement study-xiangzhou --size 864x576`，把地址换成 `--building 2271649292670252478`，帧数改成 `--frames 65`。分别以 `--hour 15.75` 和 `--hour 18.35` 运行，检查从 0 开始的第 8、20、31、54、64 帧。两次均经过 4143 个模拟步。

## 录制带声音的开门过程

下面的命令把住宅路线按约 30 帧每秒采样。运行前确保有足够磁盘空间。原始帧采用 PPM，960×600 的 849 帧约 1.47 GB。新建目录隔离每次输出，避免覆盖已有录音。可选的 FFmpeg 仅用于把原始帧与声音封装为便于查看的视频。

```sh
out=$(mktemp -d build/door-XXXXXX)
build/release/omg_runtime --headless --play --no-hud --route doorstep \
  --building 16419026036488439445 --hour 15.75 --frames 849 --size 960x600 \
  --capture-sequence "$out/frames" --capture-audio "$out/door.wav"
ffmpeg -n -framerate 30 -i "$out/frames/%05d.ppm" -i "$out/door.wav" \
  -c:v libx264 -crf 16 -pix_fmt yuv420p -c:a aac "$out/door.mp4"
```

同样的录制方法适用于其他路线。把入口和模拟时间换成下表的组合，即可在 30 帧每秒下回看完整过程。昼夜对照的两次录制分别使用空目录。香洲为研究参数生成的样区，门牌属于生成的建筑。

| 场景和门牌 | `--route` | `--hour` | 模拟步 | `--frames` |
| --- | --- | ---: | ---: | ---: |
| `plain` 9445 | `doorstep` | 15.75 | 1697 | 849 |
| `plain` 9838 | `doorstep` | 15.75 | 1629 | 815 |
| `plain` 8691 | `doorstep` | 18.35 | 1408 | 704 |
| `plain` 8691 | `frontage` | 15.75 或 18.35 | 4093 | 2047 |
| `study-xiangzhou` 3450 | `home` | 16.25 | 3849 | 1925 |

`--capture` 保存一张图，与 `--capture-sequence` 互斥。只在无头预设步行路线中使用 `--capture-audio`。混音以模拟时间为准，立体声 48 kHz、PCM16，每步 800 个采样帧。改变回读帧数不会改变声音长度。其他路线先用 1 帧读取步数，30 帧每秒时取步数的一半并向上取整。`--fps` 只限制输出过程的负载。

## 当前边界

- 地面、街面、门前步道与室内都用米。对角步道两侧可能露出土坡，生成器沿首级台阶横向与进深多点测高。短地块可缩短平台，仍要保留至少 0.68 m 的站立面。无合适净空的建筑、中庭和厂房保留外壳。
- 单人步行体半径 0.26 m、高 1.80 m，最大跨阶 0.215 m。先检查本步门扇和把手的扫过范围，再移动玩家。运动采用受控的铰链行程，尚无手臂动画、任意刚体推挤或多人争用。
- 入口、房间门和楼梯连接独立空气区。门的模拟通气量随实际角度变化，通风、人体和灯具热量影响室内读数。窗沿仍阻挡玩家，不能从窗户穿行。
- [步行存档](REPLAY.md#局部步行存档) 校验平面指纹。台阶、门轴等几何发生变化的开发版旧存档会明确报错，原文件保留。测试新版本时另选文件名。
