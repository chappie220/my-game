# 可步行示范街区

```sh
./build/release/omg_runtime --settlement walkable --seed 4 --play
```

这是 `--settlement` 下独立的示范场景，不替换已有 `study-xiangzhou`、全球或都会区生成。七个地块分布于一条主街和东侧较窄的社区街段。地块按街道、街角与坡地样段分类，用聚落种子和地块 ID 派生每栋种子。主街是 5 层底商住宅楼和办公高层，社区街段有 3–4 层底商住宅楼；另有沿街咖啡馆、便利店和两栋带 R2 地基的坡地住宅。根据街区种子抽取三套原有住宅地区风格。所有入口朝最近街段的人行道。它是固定道路拓扑上的确定性地块选择，不是把城市每个旧地块都替换成整栋内饰。

WASD 移动，左键拖动或方向键看向，Shift 跑步，E 开门或按电梯，F 反锁，右键看猫眼。沿街移动和跨门槛时只换碰撞求解器，不跳换地图或重置角色。拥有门禁的玩家可从住宅入口独立进楼。不新增原型未提供的阳台开门。

## 建筑驻留

- 启动时只构建带门窗和招牌的远景外壳；DiT 请求为零。远处不保留室内实例、楼层控制器或室内碰撞。
- 按到外框的距离触发：35 m 内安排至多一个后台生成，50 m 外退回外壳态。交付前不会把半成品换进可用状态。5 栋已激活的 LRU 上限，另允许 1 个正在生成的候选；正在进入的建筑被固定，未就绪前外壳不会被穿透。
- 三份原有网络按需载入，共享各自的 Scratchpad。推理循环仍零堆分配，场景装配的网格与碰撞体正常分配、卸载时释放。既有权重不变。
- 身在楼内时，其他地块使用远景外壳提交，当前楼按楼层/门洞可见性裁剪。这是绘制裁剪，与已经驻留、可走的碰撞区别开。

## 游戏原帧验收

```sh
runtime=./build/release/omg_runtime
"$runtime" --settlement walkable --seed 4 --headless --validation --walkable-view overview --capture overview.ppm
"$runtime" --settlement walkable --seed 4 --headless --validation --walkable-view street --capture street.ppm
"$runtime" --settlement walkable --seed 4 --play --headless --validation --walkable-view tour \
  --frames 2 --capture-sequence walkable-tour
```

第三条命令在同一局先步行进入咖啡馆，再沿街转到商住楼住宅门厅、走上三楼。第一帧在三楼公寓内。随后实际步行下楼、出门、走进坡地住宅，第二帧在坡地住宅内。日志记录两帧的 Vulkan draw 数、驻留、装配峰值和行走步进。头像高度为 1.6 m；远景鸟瞰不触发生成。

`walkable.parcels` 复核 256 种子的前缘对齐和外框无重叠；`walkable.payload` 对所有七种实际地块场景循环，比较户型、门洞、家具姿态和碰撞几何原始序列，另验证跨栋步行。用 ASan/UBSan 环境运行时可启用 LSan（受控 ptrace 环境可能不能运行 LSan）。`runtime.walkable` 用 Vulkan Validation 核对运行时读回的四个真实画面。

## 街区视觉打磨

- 两栋坡地住宅共用一张街区坡地网格。生成时以各自原有 R2 场为基准保留门廊与地基附近的采样，再把中间和外围过渡到街区公共地面。道路和人行道不参与这张网格；步行碰撞沿用原有 R2 采样。
- 路灯、行道树、花池、长椅、垃圾桶和护柱采用世界坐标下的确定性布局，在路缘带内按网格和材质实例合批。整段人行道至少保留 1.5 m 净宽；橱窗、门口、斑马线和两侧的住宅看向店铺的视廊不放设施。
- 商住楼与独立高层公寓按已生成的实心墙段选择挂画位置，避开所有门扇的保守扫掠体及已有家具。画框不改变原有导航、户型和模型权重。
- 用原来的四个机位、同一 Seed 4、同一 `--size 1152x720` 对比，并新增低空斜视图：

```sh
./build/release/omg_runtime --settlement walkable --seed 4 --headless --validation \
  --size 1152x720 --walkable-view corner --capture corner.ppm
```

新增 CTest 覆盖 256 种子的坡地/街道设施边界；现有实走和重载用例也包含道路设施碰撞。ASan 构建在七个地块各预热一次后，读取分配器的存活字节数，对比 20 轮真实场景卸载；采样前不输出日志，以免标准输出缓冲污染测量。
