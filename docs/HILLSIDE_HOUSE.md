# 两层坡地住宅

住宅是独立的场景模式，不替换行星、地表聚落或原有聚落步行入口。Stage A 和 Stage B 使用已验收的训练权重；更换地区样式不重新训练、不改变建筑坐标系或核心模型。地形、建筑、可碰撞体和最终陈设以米为单位，XY 水平、Z 向上。

## 游戏入口和验收

```sh
cmake --preset release
cmake --build --preset release
ctest --preset release
cmake --preset asan
cmake --build --preset asan
ctest --preset asan
cmake --preset debug -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset debug
ctest --preset debug -L gpu --no-tests=error

build/release/omg_runtime --hillside-house --seed 4 --style urban_modern --play
build/debug/omg_runtime --hillside-house --seed 4 --style rural_cabin \
  --headless --validation --house-view exterior --capture cabin.ppm
build/debug/omg_runtime --hillside-house --seed 4 --style coastal_villa \
  --play --headless --validation --house-view terrace --capture terrace.ppm
```

`--style` 还有 `urban_modern`（默认）、`rural_cabin` 和 `coastal_villa`。不带 `--play` 默认建筑外部展示。手动步行使用 WASD、Shift 加速、方向键或左键拖动环视、E 开关门、F 在大门内侧反锁、右键长按查看猫眼。带 `--headless` 时可用 `--house-view` 指定 `exterior`、`entry`、`living`、`flex`、`stairs`、`upstairs`、`terrace` 或 `return`；除外观外使用同一个玩家控制器推进固定输入步进，日志记录实际位移、踏步和门扇状态。不能到达会报错，不会改用坐标瞬移。离屏输出为 Vulkan 颜色附件实际回读 PPM，并非离线渲染。

运行时默认从可执行文件旁的 `assets/hillside` 载入已训练的 FP32 模型，若另行部署可传 `--house-weights` 指向包含 `a/`、`b/` 权重的目录。FP16 及两个精度的逐层 Golden 验证保留在源码树；CMake 不依赖 Python 训练环境。R2、DiT 和空间规整核心只使用 C++23 标准库；GPU 桥接仍用仓库原有 GLM、SDL3 和 Vulkan。

## 集成边界

- R2 地形以真实 Dual Contouring 三角形和法线提交，着色器按世界位置和轴向法线三平面采样，以地形来源区分天然坡面和整平地基。
- 板、墙、台阶、门框和陈设几何与实体碰撞使用同一场景数据。滑门与合页门共享交互输入，但滑轨局部跨度、门外目的地与主门锁具分别建模。
- 室内、外壳和家具共用现有材质与阴影通道。相同网格分组的实例变换由 Vulkan 实例顶点输入送入主通道与阴影通道；透明玻璃按镜头距离排序，不生成人造替代阴影。
- 居家功能组仍来自冻结的 A/B 模型加约束投影；多用房和插槽小件是规则陈设，不是二次扩散，不重训练。场景碰撞、网格上传与资源装载可分配内存；「零分配」只约束两级 12 步推理热循环。
