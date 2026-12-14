# 商住一体楼：双底商、独立住宅入口

这是 `--settlement` 接入前的独立原型。建筑从地面到五楼为一个物理场景，
不把单独运行的高层或商铺画面叠在一起。商铺及公寓仍使用此前已验收的权重：

- 咖啡馆和便利店分别调用 `assets/highrise/commercial/commercial.bin` 的既有两种条件，保留原店铺几何规整、过道和 60 cm 橱窗净带。
- 二至五楼各四户，沿用高层公寓的布局、内饰、种子派生以及 `assets/hillside/{a,b}/dit_fp32.bin` 两级住宅推理。此分支不训练或改动权重。
- 首层楼层间距 3.60 m，上层 2.97 m；18 级 U 形消防楼梯、电梯、楼板开洞与上下原位对齐。楼梯是真实踏步；电梯沿用既有按钮切层，不模拟轿厢匀速升降。
- 三扇临街入口之间没有内部门。住户从中间的带门禁玻璃门进入信箱门厅，径直走向消防楼梯/电梯；访客可进左右商铺，但不能用 E 从街面打开住户门禁。
- 上层是暖色实墙、分户窗和带护栏的突出立面阳台。当前房间窗有实体玻璃碰撞，原型阳台可从窗内和街上查看，**不提供步入阳台的门**。

```sh
./build/release/omg_runtime --mixed-use --floors 5 --seed 4 --play
./build/release/omg_runtime --mixed-use --floors 5 --seed 4 --play --mixed-guest
./build/release/omg_runtime --mixed-use --floors 5 --seed 4 --play --headless \
  --validation --mixed-view apartment2 --size 1152x768 --capture apartment2.ppm
```

用 E 操作门和电梯；公寓入户门仍保留室内 F 反锁与右键猫眼。
`--mixed-view` 的 `exterior`、`street` 分别给斜角全景和 1.6 m 临街平视图。
`apartment2`、`apartment3` 用真实步行路线经过门厅、楼梯和入户门，最后停在 1.6 m 眼高。种子 4 的三楼路线还会打开厨房门，拍到真实窗洞。
`cafe`、`store` 单独从人行道进店。它们都是游戏 Vulkan 离屏回读，不是 Blender 渲染。

```sh
ctest --preset release --output-on-failure
ASAN_OPTIONS=detect_leaks=0 ctest --preset asan --output-on-failure
ctest --preset debug -L gpu --no-tests=error
```

Release 的 `mixed.scene_*` 检查种子 0–63：各从街道试走两间商铺、
沿住宅入口实际走遍全部户门并用楼梯返回，另核对电梯、固定核心筒、
碰撞和净高。10 cm 栅格把街面排除后再对整合的首层求连通区，防止从一个
入口进入后在室内偷偷跨到另一入口。ASan/UBSan 使用同一条路径和几何
断言复测四个种子；该配置还保留已有高层与商铺测试。示例中
`detect_leaks=0` 仅针对无法运行 LeakSanitizer 的受控云电脑，普通本机可按
自己的环境开启泄漏检查。软件 Vulkan 能验画面及 Validation，不测独显帧率。
