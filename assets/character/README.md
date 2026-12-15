# 香洲人物资产

`human.glb` 是穿着服装的 MakeHuman hm08 人物。运行时只读取本地 GLB。源数据按 [CC0 1.0 Universal](https://creativecommons.org/publicdomain/zero/1.0/) 公开，各项目的程序许可与美术资产许可分开。本包仅使用数据。OMG 烘焙脚本独立实现，不包含 MakeHuman、Blender 或 MPFB 的程序代码。

## 来源与校验

| 数据 | 固定版本和许可 |
|---|---|
| hm08、形变、蒙皮、皮肤扩散参考图 | [makehumancommunity/mpfb2](https://github.com/makehumancommunity/mpfb2/tree/232321450cb8f1090efb30dd70465c6749dc94d6) 的 `src/mpfb/data`。提交 `232321450cb8f1090efb30dd70465c6749dc94d6`。[许可 C 节](https://github.com/makehumancommunity/mpfb2/blob/232321450cb8f1090efb30dd70465c6749dc94d6/LICENSE.md) 与 [CC0 全文](https://github.com/makehumancommunity/mpfb2/blob/232321450cb8f1090efb30dd70465c6749dc94d6/LICENSE.ASSETS.md) |
| 高模眼球及绑定 | [makehumancommunity/makehuman](https://github.com/makehumancommunity/makehuman/tree/a8bc2d54ff0ac92e78ff71431b1023eda42bf482/makehuman/data/eyes/high-poly) 的 `high-poly.obj`、`high-poly.mhclo`。提交 `a8bc2d54ff0ac92e78ff71431b1023eda42bf482`。[许可 C 节](https://github.com/makehumancommunity/makehuman/blob/a8bc2d54ff0ac92e78ff71431b1023eda42bf482/LICENSE.md) 与 [CC0 全文](https://github.com/makehumancommunity/makehuman/blob/a8bc2d54ff0ac92e78ff71431b1023eda42bf482/LICENSE.ASSETS.md) |
| 皮肤、虹膜、毛发和服装 | MakeHuman Community 的 [系统包目录](https://static.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html) 与 [CC0 ZIP](https://files.makehumancommunity.org/asset_packs/makehuman_system_assets/makehuman_system_assets_cc0.zip)。官方压缩包按内容摘要固定。作者为 makehuman_system，包内 `packs/makehuman_system_assets.json` 逐项标注 CC0 |

两库的 `LICENSE.ASSETS.md` 具有相同的 SHA-256。下列校验值分别对应上游输入。成品摘要在 [SHA256SUMS](SHA256SUMS)。

```text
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

在项目根目录执行。离线重建可预先将三个压缩包按上述名称放入 `build/character-sources`。首次联网下载会核对 SHA-256。采用与本次相同的 Python 3.14、NumPy 2.5.5、SciPy 1.18.1、Pillow 13.0.0 可减少跨版本的 PNG 编码差异。

```sh
python3 -m venv build/bake-venv
build/bake-venv/bin/python -m pip install numpy==2.5.5 scipy==1.18.1 pillow==13.0.0
OPENBLAS_NUM_THREADS=1 build/bake-venv/bin/python tools/bake_character_assets.py
(cd assets/character && sha256sum -c SHA256SUMS)
```

[烘焙器](../../tools/bake_character_assets.py) 从 `targets/**/*.target.gz` 读取稀疏位移。中性基形由成年男性和女性目标平均得到。17 组有符号控制以该基形为原点，组合系数见 `anatomy`。年龄负向只做小幅成年外观调整。服装、毛发、眼睛使用 MHCLO 三角权重和分轴偏移，删除被衣物遮挡的面。可见皮肤、眼球、眉睫各做一次 Catmull-Clark 细分，UV 分开插值。骨骼由 MPFB 的 `rigs/standard/rig.game_engine.json` 与 `weights.game_engine.json` 提供。每只手保留腕关节和五指各三个关节，使用 hm08 辅助立方体的中心及形变增量作为旋转中心。鞋底随脚踝，头发整体随头部运动。细分后每顶点保留权重最高的四个关节，量化到总和为 255 的无符号字节。

[贴图处理](../../tools/character_maps.py) 保留 `young_caucasian_male` 的 hm08 皮肤底色与 UV，利用面片遮蔽积分、原图细节、合成微结构和 MPFB 的 `textures/sss.png` 生成 2048² 切线法线与 ORM+SSS。眼球将 `brownlight` 的虹膜与巩膜投到原有角膜曲面。保留巩膜血丝，虹膜明度经调色后供游戏着色。原作者未说明虹膜的摄影来源。没有独立的折射层。其余贴图均为 1024²。

| 用途 | 系统包条目与处理 |
|---|---|
| 眉毛与睫毛 | eyebrow012、eyelashes02，按原透明度重采样并增强纤维局部对比，降低边缘孤立噪点 |
| 发型 0 至 5 | short01、short04、bob01、long01、ponytail01、short02。short01 在前额边界加短发片。long01 沿原网格的发束方向拆分为相互覆盖的窄片，平滑弯折并重排独立 UV，发梢长度与法线由固定种子生成。short02 向头皮贴合 |
| 胡须 0 至 3 | 无、浅胡茬、短须、长须。由 OMG 从下颌与口周的 hm08 顶点生长三组发片，纹理由脚本合成 |
| 上衣、长裤、运动鞋 | male_casualsuit06、shoes05。原始漫反射和服装法线、AO 结合合成织纹、鞋面颗粒，服装分为两个可调色部件 |

皮肤图在眼周降低偏红的色彩，按 hm08 面部 UV 的前额弧线及两侧鬓角加浅色发根阴影。头发的 `COLOR_0` 在发际线与分缝处压暗底色。阴影与颜色通道共享同一个窄范围哈希裁剪，近景的眉睫根部、透明间隙保持稳定。

## 成品统计

| 内容 | 数值 |
|---|---|
| 文件大小 | 20,828,436 B（19.86 MiB） |
| 网格 | 默认短发 88,042 三角形，所有互斥款式合计 119,130 三角形 |
| 形变与骨骼 | 17 项解剖形变，45 个关节 |
| 发型 | short01 为 3,706 三角形，long01 为 10,708 三角形 |
| 内嵌 PNG | 3 张 2048²、25 张 1024² |

## 自定义文件

`--character-asset <path.glb>` 优先于同目录 `custom.glb`，两者都未指定时使用 `human.glb`。指定文件损坏或缺失时抛出错误。详见[角色接入](../../docs/XIANGZHOU_PLAYABLE.md)。
