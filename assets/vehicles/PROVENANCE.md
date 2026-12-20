# OMG 车辆模型来源与复现

## 几何

三款模型均为本仓库为 OMG 编写的原创参数化几何，使用 Codex 辅助制作。按项目要求以 [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) 提供。没有导入外部车型、商标或第三方车体网格，因此没有对应的外部车型下载地址或原文件摘要。[SHA256SUMS](SHA256SUMS) 记录三个原始 GLB 文件的完整 SHA-256。

| 文件 | 参数预设 | 车轮 | 门 | 顶点 | 三角形 | 字节 |
|---|---|---:|---:|---:|---:|---:|
| electric_sedan.glb | electricSedan | 4 | 4 | 65,394 | 31,370 | 3,418,932 |
| trail_suv.glb | trailSuv | 4 | 4 | 63,624 | 30,368 | 3,328,532 |
| city_bus.glb | cityBus | 6 | 2 | 111,816 | 53,944 | 5,815,196 |

烘焙器 `OMG Coachwork 1.0` 的输入为 [三款车的车身和挂点](../../tools/bake_vehicle_assets.py)、[座舱与车轮](../../tools/vehicle_bake_parts.py) 和 [几何及打包规则](../../tools/vehicle_bake_geometry.py)。尺寸参照 [VehicleSpec](../../engine/physics/vehicle_spec.cpp)。车身盒中心为原点，1 单位为 1 米。OMG 的前、左、上转为 glTF 右手 Y 向上坐标 `(x,z,-y)`。所有节点使用父节点局部平移。刚性部件共用 48 B 顶点布局，包含位置、单位法线、正交切线与手性、第一套 UV。轮胎、轮辐和制动盘位于滚转节点下，卡钳和轮毂仅随悬架转向。两块屏幕分别占满自身的单位 UV。车漆、透明玻璃、灯罩和镜面采用 glTF 金属粗糙度材质参数，玻璃采用双面 BLEND。

## 扫描贴图

五套纹理以相对 URI 指向共享的本地 PNG，GLB 文件没有复制纹理数据。转移模型时需保留 `../textures/polyhaven/<材质名>/` 目录关系。所有扫描来源为 Poly Haven CC0。详细作者、原始分辨率和离线烘焙流程见 [Poly Haven 清单](../textures/polyhaven/PROVENANCE.md)，单图摘要见[纹理校验和](../textures/polyhaven/SHA256SUMS)。

| 材质 | 原始扫描 | 部位 |
|---|---|---|
| interior_leather | [brown_leather](https://polyhaven.com/a/brown_leather) | 皮革座椅、门内饰、方向盘 |
| interior_linen | [rough_linen](https://polyhaven.com/a/rough_linen) | SUV 与公交乘客座椅 |
| interior_rug | [quatrefoil_jacquard_fabric](https://polyhaven.com/a/quatrefoil_jacquard_fabric) | 地板和置物面 |
| steel | [metal_plate_02](https://polyhaven.com/a/metal_plate_02) | 饰条、踏板连杆和制动盘 |
| vehicle_rubber | [rubber_tiles](https://polyhaven.com/a/rubber_tiles) | 轮胎、仪表软包和踏板，每块约 0.375 m |

## 离线验证

在仓库根目录运行，车型生成仅依赖 Python 标准库。重烘焙会覆盖三个默认车型。替换模型前请保留自定义文件。

```powershell
python -B tools/bake_vehicle_assets.py
python -B tools/bake_vehicle_assets.py --verify
python tools/fetch_polyhaven_assets.py --verify
node tools/validate_vehicle_assets.cjs build/gait-validator/package
```

`--verify` 按相同参数在内存中重建，并逐字节比对文件和摘要。三款默认模型在 Windows x64 使用 Khronos glTF Validator 2.0.0-dev.3.10 逐一加载 GLB 与外部 PNG，均为 0 错误、0 警告。外置 URI 和未使用法线贴图的材质仍会产生信息级提示。未在此阶段进行星球驾驶画面验收。
