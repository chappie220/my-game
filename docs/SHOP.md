# OMG 沿街底商原型

咖啡馆和便利店作为独立游戏场景运行，不改变 `--settlement` 的分区、路网或建筑落点。

```sh
cmake --preset release
cmake --build --preset release
./build/release/omg_runtime --shop --type cafe --seed 4 --play
./build/release/omg_runtime --shop --type store --seed 4 --play
./build/release/omg_runtime --shop --type cafe --seed 4 --headless --validation \
  --shop-view exterior --size 1152x768 --capture cafe-out.ppm
./build/release/omg_runtime --shop --type store --seed 4 --headless --validation \
  --shop-view interior --size 1152x768 --capture store-in.ppm
```

`WASD` 行走，`Shift` 快走，方向键/左键拖动看向，`E` 开关玻璃入户门与便利店后仓门。
`interior` 实际给同一角色控制器输入行走、开门动作后才截图，视点距地面 1.6 m。
`--frontage-side south|east|north|west` 旋转整个模数、碰撞、灯光与门洞，默认南向。
`--commercial-weights` 可指定同格式的 FP16 包做复测。使用旧四类权重不能验收底商。

## 模数与内装

- 外框 9.6 × 7.8 m（74.88 m²），单层净高 3.40 m，顶板标高 3.60 m。生成结果
  `UpperSocket` 包含顶板中心、平面宽深及朝向，作为未来住宅或高层上部结构的接口；
  目前不生成上部楼层，也不覆盖街道或住宅地块。
- 临街使用真实有碰撞的橱窗、窗框与可开的玻璃门，带雨棚、灯箱和人行道路缘。幕墙前
  0.60 m 净带禁止 ≥1.50 m 家具；低矮窗边桌椅仍可贴近玻璃。吧台、甜品柜和冷柜用实心后墙。
- 咖啡馆含点单吧台、咖啡设备、甜品展示、窗边和卡座客席，点单净深 1.60 m。
  便利店含收银、热食、饮料冷柜、独立后仓和 2–3 组平行双面货架。收银有 ≥1.50 m 排队区，
  货架之间净宽 ≥1.10 m，前后各有贯通横廊。原型不模拟交易、制作食物或库存经济。
- 同一商业权重用 12 步纯高斯 Flow Matching 提议类别、数量和位置；再以参数化实物尺寸、
  走道与墙面规则约束落位。物理与可达率是**约束后的**结果，不等同于模型原始预测完全合法。

## 验收

```sh
ctest --preset release --output-on-failure
ctest --preset asan --output-on-failure
cmake --preset debug -DOMG_GRAPHICS_TESTS=ON && cmake --build --preset debug
ctest --preset debug -L gpu --no-tests=error
```

`shop.scene_*` 覆盖种子 0–63 × 两模式，轮转四种朝向。验证实际尺寸、玻璃净带、
碰撞、排队留白、平行货架间距、10 cm 栅格/角色半径 BFS，以及入口和后仓的实际开门与步行。
`runtime.shop` 捕获两种模式的外观和玩家视角，共四张 Vulkan 回读图，检查命令隔离与 Validation。
无独显时可用 Mesa llvmpipe 验证功能与图像，不把软件渲染速度当成硬件性能。
