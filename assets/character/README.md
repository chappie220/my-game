# 香洲人物资产

`human.glb` 是穿着服装的 MakeHuman hm08 人物。运行时只读取本地 GLB。MakeHuman 数据按 [CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/) 公开，各项目的程序许可与美术资产许可分开。ICT 及 InfiniteScan 分别适用 MIT 和 CC BY 3.0。随成品分发时请一同保留本页署名、改动说明和许可。OMG 烘焙脚本独立实现，不包含 MakeHuman、Blender 或 MPFB 的程序代码。

## 来源与校验

| 数据 | 固定版本和许可 |
|---|---|
| hm08、形变、蒙皮、皮肤扩散参考图 | [makehumancommunity/mpfb2](https://github.com/makehumancommunity/mpfb2/tree/232321450cb8f1090efb30dd70465c6749dc94d6) 的 `src/mpfb/data`。提交 `232321450cb8f1090efb30dd70465c6749dc94d6`。[许可 C 节](https://github.com/makehumancommunity/mpfb2/blob/232321450cb8f1090efb30dd70465c6749dc94d6/LICENSE.md) 与 [CC0 全文](https://github.com/makehumancommunity/mpfb2/blob/232321450cb8f1090efb30dd70465c6749dc94d6/LICENSE.ASSETS.md) |
| 高模眼球及绑定 | [makehumancommunity/makehuman](https://github.com/makehumancommunity/makehuman/tree/a8bc2d54ff0ac92e78ff71431b1023eda42bf482/makehuman/data/eyes/high-poly) 的 `high-poly.obj`、`high-poly.mhclo`。提交 `a8bc2d54ff0ac92e78ff71431b1023eda42bf482`。[许可 C 节](https://github.com/makehumancommunity/makehuman/blob/a8bc2d54ff0ac92e78ff71431b1023eda42bf482/LICENSE.md) 与 [CC0 全文](https://github.com/makehumancommunity/makehuman/blob/a8bc2d54ff0ac92e78ff71431b1023eda42bf482/LICENSE.ASSETS.md) |
| 皮肤、虹膜、毛发和服装 | MakeHuman Community 的 [系统包目录](https://static.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html) 与 [CC0 ZIP](https://files.makehumancommunity.org/asset_packs/makehuman_system_assets/makehuman_system_assets_cc0.zip)。官方压缩包按内容摘要固定。作者为 makehuman_system，包内 `packs/makehuman_system_assets.json` 逐项标注 CC0 |

### 扫描源与署名

- [USC-ICT/ICT-FaceKit](https://github.com/USC-ICT/ICT-FaceKit/tree/da5f95a607f5e6b37755b38d3385d7f2853732e5)，提交 `da5f95a607f5e6b37755b38d3385d7f2853732e5`，[MIT](https://github.com/USC-ICT/ICT-FaceKit/blob/da5f95a607f5e6b37755b38d3385d7f2853732e5/LICENSE)。使用 `FaceXModel/generic_neutral_mesh.obj`、README 的 Multi-PIE 顶点索引、`identity000.obj` 至 `identity023.obj`、`browInnerUp_L.obj` 和 `browInnerUp_R.obj`。公开版提供通用中性网格和以 Light Stage 扫描为基础的身份空间，没有个人原始捕获数据或光照分离贴图。许可原文见页末。
- **Infinite, 3D Head Scan by Lee Perry-Smith**，Infinite-Realities，基于 [Triplegangers](https://www.triplegangers.com/) 的作品，[原始发布](http://www.ir-ltd.net/infinite-3d-head-scan-released)。Morgan McGuire 和 Guedis Cardenas 转换并整理数据，Keijiro Takahashi 调整导入格式。取自 [keijiro/InfiniteScan](https://github.com/keijiro/InfiniteScan/tree/150b6c46ebb6a011b93ed2e0fee9b612df78281b/Assets/InfiniteScan)，提交 `150b6c46ebb6a011b93ed2e0fee9b612df78281b`。按[包内声明](https://github.com/keijiro/InfiniteScan/blob/150b6c46ebb6a011b93ed2e0fee9b612df78281b/Assets/InfiniteScan/License.txt)使用 [CC BY 3.0 Unported](https://creativecommons.org/licenses/by/3.0/)。OMG 对模型进行非刚性配准、拓扑转移及混合，对照片和位移做去光、色调匹配、重采样与法线重建。只读取 FBX 和两张图，不运行仓库中的脚本或引擎。此署名不表示原作者为项目背书。

MakeHuman 两库的 `LICENSE.ASSETS.md` 具有相同的 SHA-256。下列校验值分别对应上游输入。成品摘要在 [SHA256SUMS](SHA256SUMS)。扫描源在解压前校验整个固定归档。另附[本次扫描输入文件清单](SCAN_SHA256SUMS)，路径相对于烘焙缓存。

```text
425663f4b9773b898b5f50ed98e995d5927f3edda4ea91e1a8ac29ae803032fa  ict.tar.gz
d296f6f8d7f58afe142dde618eb1e7ba64a86b2529514729c787f44da53646d8  lee.tar.gz
88fb05d9917f020e41c629a4a06b4969d145dad50846b0e5319fc0755e7dbf8b  Assets/InfiniteScan/Head.fbx
4fc7297835e2081cb914d1a8507fc837687102eed7bd3c6bed25b72960a09e08  Assets/InfiniteScan/Textures/lambertian.jpg
2fecadf6aef2ed13a58528a7e175a806f11f1364d6a879e3c354a505c97d8d83  Assets/InfiniteScan/Textures/bump-lowRes.png
19640b8bbcc488694b24798a8fb7de9e111007bcaef8512ff830a4270c9bc927  Assets/InfiniteScan/License.txt
cfe41d173f9d9f7ae8b7fa84d12b82e71ea15d10068ab848e70b29f442405b81  mpfb.tar.gz
f3b7c08a02a0780db1ca06e1a39e32aa375b469371f89c6d735c84e07ba4c33c  mh.tar.gz
b542127a8e25547c7c29c19f2d1d2adb9a664c80396ecd694095dbc8028a0107  system.zip
f6089cba01cb570a24712b41ab8a586ccd3cc5ef53dc266ca50b95c288956d2c  LICENSE.ASSETS.md
8e761e6624b8f54536409135d1636da63b32486a90d4897f84e121d144f6fb4c  3dobjs/base.obj
b324ddb4b707721c19630bfadb87c3e3b38eed3b6e4590bb3cead43ea918f799  rigs/standard/rig.game_engine.json
9f4a773e74ce5ba08415b4f30070338e9f75bae5971b5075b10cd6b9caa58473  rigs/standard/weights.game_engine.json
e86f1572432cfd062f372adddba4eb7c2e2e31280e96c29291a970320e0a5df0  packs/makehuman_system_assets.json
```

## 重建

在项目根目录执行。需要命令行工具 [Assimp 5.3.1](https://github.com/assimp/assimp/blob/v5.3.1/LICENSE)（BSD 三条款，Colab Ubuntu 的 `assimp-utils`）。仅在烘焙时用 `assimp export -fobjnomtl` 转换固定 FBX 7400，保留 8,842 个四边形及 UV，不增加运行时依赖。离线重建可预先将五个压缩包按上述名称放入 `build/character-sources`。首次联网下载会核对 SHA-256。采用与本次相同的 Python 3.13.18、NumPy 2.4.6、SciPy 1.16.3、Pillow 13.0.0 可减少跨版本的 PNG 编码差异。

```sh
python3 -m venv build/bake-venv
build/bake-venv/bin/python -m pip install numpy==2.4.6 scipy==1.16.3 pillow==13.0.0
OPENBLAS_NUM_THREADS=1 build/bake-venv/bin/python tools/bake_character_assets.py
(cd assets/character && sha256sum -c SHA256SUMS)
```

### 配准和形变

[扫描转移](../../tools/wrap_real_scans.py) 以 ICT 顶点编号和 InfiniteScan 正侧面手工对应点定义两个薄板样条，统一到 hm08 绑定空间。保留外表面，以三角形重心坐标求邻近投影，对焊接边构成的归一化图拉普拉斯做位移正则化。位移向发顶、颈根和眼唇内缘衰减。眼、眉、服装和毛发在同一基形拟合。细分后补回局部曲率和上睑褶皱。性别、年龄、脸宽、下颌、颧骨去除头部平移后，在 24 维 ICT 基中做最小二乘拟合，只混入局部残差。内眉上提使用两侧 ICT 表情目标。中性头的骨性平面也投影到同一组身份向量。这里的 24 是烘焙选取的向量数，不能据此推断扫描人数。

形变以 hm08 的绑定坐标定位，位移以毫米定义。先塑造眉弓、眶缘、鼻背、颧弓、颊凹、颏部及下颌角，性别目标另控制下颌收束和喉部轮廓。胸锁乳突肌、喉结、锁骨和胸骨上窝使用同一套颈部轮廓生成网格与法线细节。眼睑、鼻翼沟、鼻唇沟、人中、唇峰和颏唇沟在细分后加局部起伏并写入纹理。眼球接触区受保护。烘焙时检查中性及性别端点的细分头部镜像偏差不超过 0.4 mm，另测端点眼裂可见面积。

`lambertian.jpg` 是 4096² 8 位照片底色。按通道在对数空间减去低频光照，向 hm08 底色传递相对色差并衰减胡茬、眼球和接缝区域。`bump-lowRes.png` 是上游由实扫位移缩小、锐化、填缝后的 1024² 8 位图。逐纹素投影到 Lee 三角形再查其 UV，混入高频高度后在目标 UV 中求导。输出 16 位只保留运算精度，无法恢复缺失的扫描细节。手部仍用统一调色的 MakeHuman 底图。

成品 `human.glb` 的 SHA-256 为 `6b156a34dbbb6859c707debd40ff30d2052cdf39fc7fdbf21ebc120fdf342129`。

[烘焙器](../../tools/bake_character_assets.py) 从 `targets/**/*.target.gz` 读取稀疏位移。中性基形由成年男性和女性目标平均得到。用 CC0 的 asym 和 ICT 表情目标调整左右眉弓、眼裂、鼻梁、下颌与嘴角，沿唇部 UV 内缘收紧上下唇。先调整基形再拟合附件。17 组有符号控制以该基形为原点，组合系数见 `anatomy`。年龄负向只做小幅成年外观调整。服装、毛发、眼睛使用 MHCLO 三角权重和分轴偏移，删除被衣物遮挡的面。可见皮肤、眼球、眉睫和上衣各做一次 Catmull-Clark 细分，UV 分开插值。骨骼由 MPFB 的 `rigs/standard/rig.game_engine.json` 与 `weights.game_engine.json` 提供。每只手保留腕关节和五指各三个关节，使用 hm08 辅助立方体的中心及形变增量作为旋转中心。鞋底随脚踝，头发整体随头部运动。细分后每顶点保留权重最高的四个关节，量化到总和为 255 的无符号字节。

[贴图处理](../../tools/character_maps.py) 在浮点空间处理皮肤，再将 2048² 的底色、切线法线写成 RGB16 PNG，将 ORM 与扩散遮罩写成 RGBA16 PNG。上游底色仍来自 8 位图。新增的色调、微地形和粗糙度计算保留高精度。导入时 libpng 保留 16 位样本，只有底色的 RGB 做 sRGB 到线性转换。三图均以 RGBA32F 上传，含 12 级 mip，理论纹素总量约 256 MiB。其余 25 张贴图为每通道 8 位的 1024² PNG。GLB 内不使用索引色。

| 部件 | 数据与处理 |
|---|---|
| 皮肤 | 在 `young_caucasian_male` 底色上按 hm08 面部 UV 调整血色、眼袋、唇纹、雀斑与毛孔。扰动的三组交叉皮沟、分区毛孔和浅皱纹生成切线法线，皮脂区及唇缝共同调节 0.48 至 0.68 的粗糙度。面片遮蔽积分给出 AO，MPFB 的 `textures/sss.png` 和局部薄组织权重写入 ORM 的 A 通道。金属度恒为零 |
| 眼睛 | `brownlight` 的两块虹膜投到角膜外壳，保留巩膜血丝，增加径向纹理、虹膜小环与角膜缘。着色器以折射率 1.376 将视线投向虚拟虹膜平面后调色，以约 1.1 米的注视距离估算会聚。细分眼球与眼睑的深度交点给出眼裂上下界。独立 eye_occlusion 壳将透光率写入顶点颜色，独立 tearline 曲面沿下缘携带同一组形变增量，粗糙度 0.04。两层共用眼球贴图。上睑遮蔽沿各列绑定眼裂高度的前 23.5% 衰减，插值和捏脸后为近似。39 组主放射束和两层细纹兼顾头像与微距，瞳孔与角膜缘独立调节 |
| 眉睫 | 保留 eyebrow012 与 eyelashes02 的网格，在各自 UV 岛上以两倍边长绘制渐细的曲线，再缩小到 RGBA 图。眉毛和头发共用 hair_color 乘数，分层绘制眉头、眉峰和渐细眉尾。下睫毛单独控制密度、透明度和长度 |
| 发型 0 至 5 | short01、short04、bob01、long01、ponytail01、short02。两种主发型沿前额开边生成多层发片，按 UV 边距和顶点覆盖率羽化。按弧长随机分布弯曲碎发，short01 在发帽上先处理额角后移、鬓角收束与头顶体积，再按面积在细分发顶生长 1,590 束渐细短发。太阳穴发丝缩短并沿头形向内弯。long01 的支撑层与发束共用波浪形变，外层叠加不同宽度和相位的发束，颊侧各有 17 条短导向。short02 向头皮贴合 |
| 胡须 0 至 3 | 无、浅胡茬、短须、长须。每款沿下颌与口周按面积分层摆放 4,800 束毛囊，单片采样 32×16 图集中的多根渐细纤维，避免整图缩小为矩形色块 |
| 服装与鞋 | male_casualsuit06、shoes05。上衣、长裤分开调色。按衣领边界抬高包边并添加罗纹、棉针织与重力褶皱。牛仔斜纹结合磨损和缝线遮蔽，鞋面区分颗粒、织物与橡胶 |

## 渲染约定

角色发片在 glTF 中使用 `MASK`。导入器为标签 6 保留 `COLOR_0.a`，构建角色网格时用 `metalRough.x` 的 [2,3] 表示沿 V 的发片、[4,5] 表示沿 U 的眉毛、[6,7] 表示 short01，区间内偏移量为顶点覆盖率。通用单次裁剪的 [0,1] 保持原语义。阴影通道按纹理和顶点透明度裁剪。着色器 ABI 19 在裁剪阴影阶段之间传递三分量 UV 与透明度，Scene 布局未变。

颜色通道在密度修正后以 0.94 分离写深度的发芯与不写深度的细发。细发在不透明物和植被之后、玻璃和天气之前混合。HDR 的 RGB 按源透明度混合，A 取最大值，保留皮肤与水面标签。天空背景上额外用第二张图的 R 通道累计细发、玻璃和降水的覆盖率，减少发梢透出过亮的天空。第二个 RGBA32F 附件用峰值标记细发覆盖区，并保存皮肤高光与绒毛散射。扩散仅处理未被细发覆盖且扣除这些项的光照，之后复原中心高光。高亮长发即使顶点透明度低于阈值，密度修正后仍可能写入深度。short01 写深度的支撑层使用漫反射，外层发束使用 Marschner 的 R、TT、TRT 三路径近似，皮肤扩散在 0.8、2.2、5.9 毫米采样，拒绝跨材质、色度突变和深度差达到 3.8 毫米的像素。

影棚采用 0.34 弧度垂直视场，等效焦距随成像面尺寸变化。主光偏轴 40°、抬高 28°，以定向阴影和同向局部灯近似，皮肤着色对矩形灯做四点积分，共用中心可见度与衰减。眼高处主光与暖补光的入射强度比为 3:1。另有后侧轮廓光、角膜矩形反光和径向渐暗背景。用 `--settlement study-xiangzhou --play --headless --xiangzhou-view` 选择 `front`、`three-quarter`、`female`、`bust`、`full`、`creator`、`beard` 或 `skin-macro`。行星机位使用 `--planet --play --headless --xiangzhou-view street` 或 `sun-portrait`。后者使用独立外观草稿，不读取世界存档。

## 成品统计

| 内容 | 数值 |
|---|---|
| 文件大小 | 67,769,788 B（64.63 MiB） |
| 网格 | 默认短发且无胡须时 147,864 三角形，所有互斥款式合计 217,380 三角形 |
| 形变与骨骼 | 17 项解剖形变，45 个关节 |
| 发型 | short01 为 42,560 三角形，long01 为 22,496 三角形 |
| 内嵌 PNG | 3 张 2048²、25 张 1024² |

## 自定义文件

`--character-asset <path.glb>` 优先于同目录 `custom.glb`，两者都未指定时使用 `human.glb`。指定文件损坏或缺失时抛出错误。详见[角色接入](../../docs/XIANGZHOU_PLAYABLE.md)。


## ICT-FaceKit 许可原文

```text
MIT License

Copyright (c) 2020 USC Institute for Creative Technologies

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
