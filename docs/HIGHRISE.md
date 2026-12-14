# 高层建筑原型

高层建筑是独立的运行模式，不改动现有 `--hillside-house`、`--planet`、
`--settlement` 和原有 `--play` 的行为。它使用局部米制坐标（Z 向上），
临街面朝局部 −Y。当前原型只生成一栋建筑及其前街，不把它自动部署到行星或城市地块。

```sh
cmake --preset release
cmake --build --preset release
./build/release/omg_runtime --highrise --mode apartment --floors 5 --seed 4 --play
./build/release/omg_runtime --highrise --mode office --floors 5 --seed 4 --play
```

- `WASD` 移动，`Shift` 快走，方向键或左键拖动转动视角。
- 门前对准门扇，按 `E`。公寓入户门可从室内按 `F` 反锁、右键看猫眼。
- 对准候梯厅按钮，`E` 到下一层，`Shift+E` 到上一层。电梯是这里的楼层快捷切换，
  不模拟轿厢平移，也不替代消防楼梯。楼梯需要实际逐踏步行走。

## 生成、碰撞与布置

| 模块 | 路径 | 职责 |
| --- | --- | --- |
| 骨架 | `game/highrise/scene.cpp` | 1F 大堂、幕墙、公共走廊、竖向核心筒、楼板开洞和 U 形梯 |
| 户型 | `game/highrise/apartment.cpp` | 每户派生种子调用原 Hillside Stage A/B。复用已训练权重，不为本原型重训住宅。 |
| 商业 | `game/highrise/clusters.cpp` | 将扩散提案规整到互不冲突的功能区域，将一个工位组、会议桌组或前台槽扩展为多件可碰撞陈设。 |
| 步行 | `game/highrise/motion.cpp` | 与现有第一人称 Intent 一致，支持真实阶梯支撑、门板碰撞和楼层快捷切换。 |
| 渲染 | `game/runtime/highrise_view.cpp` | 复用 Vulkan 实例/阴影流程，按楼层、房间与门洞筛选不透明陈设，有序提交透明面。 |

训练和导出文件在 `tools/commercial`；运行时不需要 Python、PyTorch 或推理库。
核心权重位于 `assets/highrise/commercial`，FP32/FP16 文件用同一 OMGMIC02
格式；`--commercial-weights <路径>` 可用于测另一精度。高密度办公陈设不增加
24 个推理槽。房间类别条件不传预摆家具位置；推理用纯高斯输入，12 步欧拉积分。
生成后的合法性投影与居民布局的权重推理是不同阶段，不能把投影后的零穿模当作模型原始输出。

## 游戏截图与回归

```sh
./build/release/omg_runtime --highrise --mode office --floors 5 --seed 4 \
  --headless --validation --play --highrise-view meeting --size 1152x768 --capture office.ppm
ctest --preset release --output-on-failure
ctest --preset asan --output-on-failure
cmake --preset debug -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset debug
ctest --preset debug -L gpu --no-tests=error
```

其他拍摄位置：`exterior`、`entry`、`lobby`、`frontage`、`stairs`、
`corridor`、`apartment`、`office`、`meeting`、`pantry`、`elevator`。
室内拍摄位置由与交互相同的控制器走到，截图在 Vulkan 后端从颜色目标读回。

64 种子的步行和静态几何联合验收（两个模式各自运行，4、5、6 层轮换）：

```sh
./build/release/omg_highrise_motion_tests assets 64 0 both 0
```

重新训练商业模型时，在隔离的 Python 环境安装 NumPy/PyTorch（这些依赖仅用于离线训练）：

```sh
python3 tools/commercial/dataset.py build/commercial/data.npz
python3 tools/commercial/train.py build/commercial/data.npz build/commercial/trained.npz
python3 tools/commercial/export.py build/commercial/trained.npz build/commercial/export
```

### 幕墙与吊顶

每层四侧玻璃幕墙登记为独立的墙段，带 `no_tall_wall_furniture` 标记。
高度 1.50 m 以上的家具须保留幕墙室内侧 0.60 m 净带。商业书柜只沿公共核心筒侧的
实墙段贴放，完整柜背不得跨门洞或压住玻璃；会议室仍以玻璃隔断为主，仅在核心筒侧给
书柜保留一小段实墙。公寓把幕墙净带传进既有内饰后处理，不改变模型输入或权重。
标准层的楼板、主屋面只在朝下的面使用哑光白饰面，保留脚下原材质和首层大堂暖木吊顶，
不新增碰撞体，也不改变楼梯井。 `highrise.curtain_seed_*` 分片对两种模式逐一检查
64 个种子，含幕墙标记、遮挡、书柜实墙支撑、家具碰撞和门洞。
