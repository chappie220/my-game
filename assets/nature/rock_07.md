# 星球巨石扫描原型

`Element::boulder` 的 1 号变体取自 Jenelle van Heerden 的 [Poly Haven Rock 07](https://polyhaven.com/a/rock_07)，许可为 [CC0](https://polyhaven.com/license)。仅在离线烘焙时请求 [官方文件清单](https://api.polyhaven.com/files/rock_07)。

| 原始文件 | SHA-256 |
| --- | --- |
| [glTF 1K](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/rock_07/rock_07_1k.gltf) | efcc2dcaa133ff8ad5c865dc2135772e8f5dbc83fa38db2ee2cf25382436b6e6 |
| [网格缓冲](https://dl.polyhaven.org/file/ph-assets/Models/gltf/8k/rock_07/rock_07.bin) | e4a532a6d6cf4a08c288f501b790f32cba0528136a29959ce774c3cd39369e7e |

从原始 14,844 个三角形按极角和方位角求射线最外层交点，生成 528 面与 144 面双 LOD 外壳。该方法保留侵蚀轮廓，内凹倒悬处只取最外层。按巨石布点契约拟合为高 0.90 m、水平半径 0.79 m，最低点 -0.01 m。新极坐标 UV 在地下收口，材质沿用星球花岗岩贴图。重算面积加权法线和切线并按 30000 定点量化，发布前再次正交化。

项目根目录下用 Python 3.13 和 NumPy 2.3.2 执行以下命令。首条下载到构建缓存，次条仅使用缓存，最后一条只需 Python 标准库，摘要按 LF 换行计算。

```sh
python tools/bake_rock.py
python tools/bake_rock.py --offline
python tools/bake_rock.py --verify
```
