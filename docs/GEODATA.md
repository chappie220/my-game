# 外部地理资料与校准边界

截至 2026-12-12，只核查了产品目录、规范和许可。没有下载样本、转换图层或将现实地理数据接入引擎。下列版本是候选参照，表中年份不代表 OMG 的观测年份。[全球规划](CIVILIZATION.md)和[区域画像](REGIONS.md)仍由本项目的行星、环境、配置、种子和生成器版本产生。广西、广东等名称用于描述设计偏好，不能据此推断现实行政边界或实测精度。

## 具体产品与可比较量

| 候选产品及来源 | 版本与时间 | 覆盖、分辨率、坐标系 | 可做的离线比较 |
|---|---|---|---|
| [ESA WorldCover Map](https://esa-worldcover.org/en/data-access) | [2021 v200](https://doi.org/10.5281/zenodo.7254221)，2022 年发布 | 全球陆地覆盖产品，3° × 3° 分块的 COG，标称 10 m，WGS 84 经纬度 EPSG:4326。实际范围取有效像元掩膜 | 按可比气候、地形分组，统计树木、耕地、建成区、湿地和水体面积占比。建成覆盖不能直接区分住宅与工业，耕地不能直接识别水稻 |
| [欧委会 JRC 的 GHS-SMOD](https://data.jrc.ec.europa.eu/dataset/a0df7a6f-49de-46ea-9bde-563437a6e2ba) | R2023A，选取 [E2020 的 V2-0 包](https://jeodpp.jrc.ec.europa.eu/ftp/jrc-opendata/GHSL/GHS_SMOD_GLOBE_R2023A/GHS_SMOD_E2020_GLOBE_R2023A_54009_1000/) | 全球 1 km 分类栅格，World Mollweide 等面积投影，产品代号 54009。保留文件 WKT，避免把 ESRI:54009 写作 EPSG 编号 | 比较城乡梯度和连片高密度聚落面积分布。分级值不能当作人口数或单栋高度 |
| [FAO 与 IIASA 的 GAEZ v4 雨养玉米土壤与地形适宜性](https://data.fao.org/catalog/iso/fd3fc7ff-07d3-477a-a905-c46dbecc9dcc) | 2021-05-01 发布，分别选择高投入 `siHr_sst_mze` 和低投入 `siLr_sst_mze` | 全球 GeoTIFF，43,200 × 21,600，30 角秒，赤道附近约 1 km，WGS 1984 经纬度 | 若取得相应用途授权并核准年代，再按土壤与坡度比较雨养玉米适宜性排序。该层不提供灌溉供水量或实际产量 |
| [OpenStreetMap Planet PBF 目录](https://planet.openstreetmap.org/pbf/) | 候选快照 `planet-260105.osm.pbf`，2026-01-05。以[快照时点](https://wiki.openstreetmap.org/wiki/Planet.osm)和文件摘要确定版本 | 全球矢量，[节点采用 WGS 84 经纬度](https://wiki.openstreetmap.org/wiki/Nodes)，无固定地面分辨率。数据完整程度随区域变化 | 分层统计道路长度、路网交叉口度数和建筑基底面积分位数。桥隧分层过街不能直接计作平交，缺少建筑记录的区域不能推定无人 |

GAEZ 需要逐图层核查。[FAO 的 v4 说明](https://www.fao.org/gaez/gaezv4/en)给出 2010 总体基期和 1961 至 2010 年历史气候，许多结果为 5 角分。上述特定雨养玉米数据目录的时间字段却列出 2041 至 2099 年。正式采用前应从分层元数据确认适用时期与情景，不能把发布日期当作观测期，也不能套用[另一套 5 角分适宜性服务](https://gaez-services.fao.org/server/rest/services/res05/ImageServer)的空间参数。

## 许可与署名

- **WorldCover** 采用 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)。按 ESA 发布时的指引引用 Zanaga 等（2022）、以上 DOI 及指定参考论文，标明许可及裁剪、重投影、汇总等改动。发布含该图层的地图时按 [ESA 署名模板](https://esa-worldcover.org/en/data-access)标注「© ESA WorldCover project 2021 / Contains modified Copernicus Sentinel data (2021) processed by ESA WorldCover consortium」。
- **GHS-SMOD** 的 [JRC 数据记录](https://data.jrc.ec.europa.eu/dataset/a0df7a6f-49de-46ea-9bde-563437a6e2ba)列明 European Commission reuse notice。注明 Schiavina、Melchiorri、Pesaresi，European Commission, Joint Research Centre，产品、历元、版本与记录链接，说明改动。发布前还需核对所选包的 `copyright.txt` 与第三方权利。
- **GAEZ** 的[上述特定图层](https://data.fao.org/catalog/iso/fd3fc7ff-07d3-477a-a905-c46dbecc9dcc)列明 [CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/)。适用时注明 FAO、IIASA、图层名称、版本、来源、许可和改动，遵守非商业及改编材料的相同方式共享要求。当前不采用该层做可能面向商业发布的参数校准。不能由 [FAO 统计数据库一般条款](https://www.fao.org/contact-us/terms/db-terms-of-use/)推定所有图层可商用。
- **OSM** 数据遵守 [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/)。公开使用相关成果时，按 [OSMF 游戏与地图署名指引](https://osmfoundation.org/wiki/Licence/Attribution_Guidelines)在游戏菜单或制作人员页、地图相应位置显示 [© OpenStreetMap contributors](https://www.openstreetmap.org/copyright) 和许可信息。分发数据时随附许可或链接。区分地图等制成作品与衍生数据库。若公开使用衍生数据库或由它制作的作品，应按第 4.4 至 4.6 条处理数据库的相同方式共享与机器可读副本或完整变更提供义务，网上提供副本或变更文件须免费。不能假定聚合统计必然免除义务。保留来源隔离，先核清实际提取和发布方式。

## 可复现的离线校准流程

下列步骤是接入前的设计要求。当前仓库未实现地理数据导入器。

1. 为每个实际输入保存清单。记录产品、图层、作者、原始链接、版本、基期和情景、获取时间、空间范围、分辨率、轴序与单位、完整 CRS、NoData、许可原文链接、署名、允许的用途、文件长度和 SHA-256。归档具体快照，拒绝用可变的 `latest` 名称作为版本。
2. 固定转换器版本、依赖版本、空间裁剪范围、类别映射、抽样策略和统计分组。栅格按有效像元与目标区域的交叠面积汇总，类别编码不做线性插值。矢量先补齐引用、按对象类型和 ID 去重，验证闭环、孔洞与桥隧层级，再用适合当地的米制坐标或测地方法统计长度和面积。对经线接缝拆分几何，检查跨片合计和有效覆盖率。
3. 只比较同一尺度和环境组的统计分布，独立留出检验地区，记录样本量、偏差和缺测。局部道路坡度、地块边界和农田灌溉仍读取 OMG 实地勘测。外部坐标、建筑轮廓和道路拓扑不进入生成场景。缺测单独记账，降低置信度，不计入有效面积。
4. 用输入摘要、转换器版本和规范化选项派生内容 ID。稳定排序，正序、逆序及并行处理应得到相同输出摘要。以跨接缝小样本和损坏输入验证面积守恒、无效坐标、错误 CRS、丢失引用以及输入预算。失败时保留上一份已核验的配置，不发布半成品。经核准的参数变更应带版本进入配置，并重新执行固定种子回归。
