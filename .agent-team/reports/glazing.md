# OMG-GLASS-001 建筑玻璃验收

基准为 main 的既有未提交街道工作区（提交前缀 `af5a681`）。实现由 studio-cto 负责。首轮下列源文件的摘要在本地和 Colab 均为 `d42a84d27c4af32922e5755d22af150ff780254f4af9bfa39a39dff0458e7727`，记录见 `build/glazing/remote.txt`。

```bash
sha256sum engine/settlement/{buildings.cpp,glazing.hpp} game/settlement/{walkable_facade.cpp,walkable_facade.hpp,walkable_targets.cmake} game/runtime/{walkable_view.cpp,home_street.cpp,home_mesh.cpp,home_mesh.hpp} shaders/material/{mesh.frag,facade.glsl} tests/{envelope.cpp,walkable_props.cpp} | sha256sum
```

## 诊断和修改

原图 08 的右侧办公楼、底商及部分住宅窗，09 的市场橱窗都出现重复的浅色水平条。原着色器按窗格种子为约 59% 的普通窗混入百叶。混合楼店面与楼上住宅又使用同一简模玻璃编码，门扇的颜色索引也会与办公玻璃混淆。

[材质用途和反射](../../docs/DIFFUSION_WORLD.md#街区立面与阳台)改为按开间决定用途。简模只对缺少实体框架的开间补窗梃。单独的玻璃门、窗和代理立面沿用原有顶点布局。店面、住宅入口各自分批，未增加贴图、着色器绑定或渲染通道。室内遮挡按视线求取首个交点，物体深度仅用于外观，实体店铺的家具、碰撞、采光和玻璃透明路径保持独立。

## 独立复核

- independent-code-reviewer 首轮指出缩减外壳入户门的米制坐标会重复房间，部分测绘玻璃已有实体横梃却会再叠加解析窗框。归一化入口侧窗、门扇和顶窗，补上实体框架标志后，复核首轮候选通过。
- test-engineer 对首轮摘要独立运行 Python 数值检查。48 种实窗标签和 27,648 组单精度代理编码解码正确，468,180 条视线均到达室内首个交面。10 组入口纹理坐标和 1,536 组不同墙面、开闭状态的窗扇坐标检查通过。这些计算与编译、运行时和目视检查分开记录。

## 构建与测试

执行 `bash /root/code/my-game/build/colab-cache/run_street_fixtures_burst.sh`，使用其退出清理逻辑。未修改脚本。Colab 实例为 8 核、50 GiB、Ubuntu 24.04、GCC 14.2，使用 Release 预设并发 8。主记录在 `build/glazing/burst.log`。264 步构建完成，GCC 在既有商店货架排序处报告数组边界警告。改动涉及的源文件未报告警告。17 个模块另用 `spirv-val --target-env vulkan1.3` 逐项验证，见 `build/glazing/extra.log`。

脚本选中的 CPU CTest 11 项和 CityRoads、Envelope 合计 17 项全部通过。新增检查覆盖 257 个种子的街面开间用途、测绘近远景玻璃标志及代理阳台开间数。在同一实例额外编译并执行 `omg_home_tests --gtest_filter='HomeGlazing.*:HomeStreet.*'`，10 项全部通过，见 `build/glazing/hometests.log`。

首轮 4 项 Vulkan 运行时测试通过，四张 1280×720 图片与日志保留在 `build/glazing/first/`。08 和 09 的百叶已消失，但 09 市场内部的商品轮廓连成粗糙的锯齿状。第二轮只修改 `shaders/material/facade.glsl`，给柜体限定左右边界，在两层货架上分开显示商品，按像素覆盖率滤除远处细节。办公室的玻璃反射按左右窗扇轻微变化，结构柱区分亮面与背光面。

## 最终候选

第二轮源文件摘要为 `7f3e5309b70caadce75a9587337f04cc60c162512b69b6671accfc0f5af98f8e`，已和 `build/glazing/remote-final.txt` 核对。independent-code-reviewer 确认只有立面着色器不同，静态复核通过。test-engineer 对 72,896 个货柜样本、41,888 个办公结构样本及 60,060 个镀膜样本独立检查，柜体外墙色不变，结构未越过玻璃，菲涅耳系数在 0 至 1 之间。

最终构建及运行日志见 `build/glazing/final-burst.log`，17 个 Vulkan 1.3 模块复验及 HomeGlazing、HomeStreet 复测见 `build/glazing/extra-final.log`。再次执行原自停脚本，Release 构建、11 项 CPU CTest、17 项聚落测试和 4 项 Vulkan 运行时 CTest 全部通过。另跑的 10 项门窗和街道外壳测试通过。两轮均由脚本自动停止，最终 `colab ls` 和 `colab sessions` 都报告无活动实例。

## 四个街景

在 `build/realistic-nature-previews/` 直接查看最终 1280×720 PNG。四份同名日志均启用核心与同步验证，未检出 VUID、验证错误或警告。原图与首轮回读分别保存在 `build/glazing/before/` 和 `build/glazing/first/`。

- 08 的办公楼上部呈冷蓝色天空反射，近地层较暗，窗框与结构层次可辨。底商陈列和上层住宅分开着色，未见原先反复出现的浅色横条。
- 09 的市场可见两层货架、商品和前方柜台，原先连成锯齿形的货物轮廓已消失。右侧咖啡馆仍能透过玻璃看到桌椅。
- 07 路口后方的公寓窗保持暗色，05 的车窗、车漆和街道标线正常。远景无法辨别室内小件。
- 同位置亮度抽查见 `build/glazing/pixels.log` 与 `pixels-final.log`。对 PNG 的 8 位 RGB 用 0.213、0.715、0.072 加权，按行求均值。08 办公楼底层矩形 [1110,1159) × [481,525) 的行均值标准差由 10.65 降至 0.49。09 市场 [611,640) × [492,529) 由 9.63 降至 3.84，已加载咖啡馆 [1163,1190) × [488,535) 的整体均值仍为 96.50。这些指标只辅助确认同一位置的变化。

原图和最终回读的 llvmpipe 日志中，08 单帧 last_gpu_ms 分别为 43.793、29.309，09 分别为 43.057、29.097。不同实例的单帧观测不能证明提速，未测实体显卡。代理窗使用解析室内和环境光，无法逐物体反射街景。
