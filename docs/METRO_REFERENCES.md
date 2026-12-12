# 都市圈样区的现实数据和适用范围

核对时间为 2026 年 12 月 12 日。对应[固定样区注册表](../engine/settlement/metro/plan.hpp)和[生成说明](METROPOLITAN.md)。引擎离线读取表中选定的数值。它不联网抓地图，也不把统计表的地名解释成行星经纬度。样区使用自研行星的地形、气候、水系、路网和地块。相同地名的不同口径不能拼成一份现状测绘成果。

## 哪些数值进入规划

面积单位为 km²，人口单位为万人。表内的“推算”表示 C++ 参数留为零，交给规划器求解。导出时 `budget_source` 标明基准取值、模型推算或用户指定，`area_km2` 列出球面实算结果。人口在区域分配时预留，计入该种子的世界总人口。就业岗位、建筑数量、城区位置及所有几何均由引擎计算。

| 样区 | 范围面积 | 开发边界内面积 | 建成区 | 人口 | 人口口径 |
|---|---:|---:|---:|---:|---|
| guangzhou 广州 | 7,434.40 | 2,135.00 | 1,431.83 | 1,910.10 | 2025 年末常住人口 |
| shenzhen 深圳 | 1,997.47 | 1,130.74 | 987.31 | 1,824.85 | 2025 年末全市常住人口，范围差异见下 |
| zhuhai 珠海全市 | 1,725.07 | 525.16 | 推算 | 254.31 | 2025 年末含横琴 |
| xiangzhou 香洲区 | 539.76 | 推算 | 推算 | 144.35 | 2025 年末香洲行政区 |
| jinwan 金湾区 | 570.99 | 推算 | 推算 | 46.80 | 2025 年末分区 |
| doumen 斗门区 | 614.32 | 推算 | 推算 | 63.16 | 2025 年末分区 |
| guilin 桂林 | 2,767.00 | 推算 | 128.81 | 144.46 | 2024 年城建统计市区人口 |
| liuzhou 柳州 | 3,555.16 | 推算 | 261.88 | 235.55 | 2024 年城建统计市区人口 |
| nanning 南宁 | 9,947.00 | 推算 | 464.87 | 680.89 | 2024 年城建统计市区人口 |

另有 `river`、`coast`、`mountain`、`satellites`、`farms` 五组地理压力测试。它们直接使用世界需求和可建设条件，不主张与现实地名一一对应。小镇 5–30、中型城市 50–200、大型城市 200–600、超大都市 600–1,500 是项目的设计区间。

## 珠海全市和三区

[《2025 珠海统计年鉴》概述第 18 页](https://tjj.zhuhai.gov.cn/attachment/0/423/423622/3867223.pdf#page=18)列出 2023 年度国土变更调查的土地面积。三项相加为 539.76 + 570.99 + 614.32 = 1,725.07。全市另有海域，海域不计入土地预算。

[珠海市统计局《2025 珠海市人口规模及分布情况》](https://tjj.zhuhai.gov.cn/tjsj/tjzl/tjjpcgb/content/post_3927164.html)按 2025 年全国 1% 人口抽样调查公布年末数。表中三区的常住人口合计 254.31 万，城镇化率依次为香洲 99.93%、金湾 96.20%、斗门 66.59%，按已公布的百分比反算约 231.329 万城镇人口，与公报 231.33 万相符。全市城镇化率 90.96%。导出的 `reference_urban_percent` 仅供比对人口构成，不能拿来乘土地面积。全市和各区各自运行独立的世界配置，不会将全市人口与三区相加。

[珠海市政府印发的国土空间总体规划](https://www.zhuhai.gov.cn/zw/ghjh/sjghjh/content/post_3764698.html)及其[原件](https://www.zhuhai.gov.cn/attachment/0/394/394348/3764698.wps)给出的全市开发边界为 525.16。其中集中建设区 522.04 含规划用地，特别用途区 3.12。两项均不能独立作为现状建成区。未从上述同范围资料核实全市或三区的现状建成区面积，故这些目标均由模型推算。

[香洲区政府区情](https://www.zhxz.gov.cn/xzgk/index.html)及[2025 年统计公报](https://www.zhxz.gov.cn/xxgk/tjxx/content/post_3920662.html)明确统计涵盖本部、横琴粤澳深度合作区、高新区和万山海洋开发试验区。[区本部招聘介绍](https://www.zhxz.gov.cn/xxgk/rsxx/rczk/content/post_3791779.html)给出的 187.18 对应九街一镇。[香洲分区规划介绍](https://www.zhuhai.gov.cn/sjb/xw/yw/content/post_3809935.html)和[引用规划的环评资料](https://ssthjj.zhuhai.gov.cn/attachment/0/432/432018/3896501.pdf#page=4)中 9,334 公顷折合 93.34，属于另一规划范围。以上两数均未套入 539.76 的全区样本。

## 广州和深圳

- 广州行政面积见[广州统计手册](https://tjj.gz.gov.cn/attachment/7/7951/7951817/10252464.pdf#page=34)。[市规划和自然资源局建成区公告](https://ghzyj.gz.gov.cn/gkmlpt/content/10/10714/mpost_10714471.html)截至 2025 年 10 月 31 日。[开发边界答复](https://ghzyj.gz.gov.cn/hdjl/ywzsk/gtkjgh/content/post_10061039.html)引用《广州市国土空间总体规划（2021—2035 年）》，2,135 是规划边界内面积。[市统计局人口通报](https://tjj.gz.gov.cn/stats_newtjyw/tjsj/tjgb/qtgb/content/post_10802670.html)给出年末人口和 87.56% 的城镇化率。
- [深圳市规划和自然资源局 2026 年 4 月答复](https://www.sz.gov.cn/hdjlpt/detail?pid=3391882&via=pc)明确陆地和建成区两项都不含深汕。[深圳总体规划](https://www.sz.gov.cn/zfgb/2025/gb1362/content/post_12008582.html)列出开发边界。[深圳市 2025 年统计公报](https://tjj.sz.gov.cn/gkmlpt/content/12/12803/post_12803919.html)列出全市人口和 99.79% 的城镇化率。人口仅作独立需求基准，未把不同发布口径相除后宣称为同范围实测密度。

## 广西三个市区

[广西统计年鉴 2025 表 8-9](http://tjj.gxzf.gov.cn/tjsj/tjnj/material/tjnj20200415/2025/zk/html/08-09.jpg)给出 2024 年数据。按[第八章指标解释](http://tjj.gxzf.gov.cn/tjsj/tjnj/material/tjnj20200415/2025/zk/html/zb08.pdf)和[建成区指标解释](http://tjj.gxzf.gov.cn/tjsj/tjnj/material/tjnj20200415/2025/zk/html/zb11.pdf)，市区含相应行政范围内水域，不含辖县及县级市。人口列采用该表的市区城建统计口径。桂林、柳州、南宁另列的城区面积分别为 612.63、501.78、919.64，城区人口分别为 105.24、179.36、455.24 万。不能把城区面积填入城镇开发边界，也不把地级市全域人口套在市区面积上。引擎勘测会保留河道和湿地，剔除海面，实际边界与统计区划的形状不相同。

## 如何复核

`MetroPlanning.ZhuhaiAndItsThreeDistrictsUseSeparateCatchments` 校验分区合计、原表四舍五入、人口和岗位分配及地形差异。`MetroPlanning.Guangxi`、`MetroPlanning.Guangzhou`、`MetroPlanning.Xiangzhou` 和 `MetroPlanning.Shenzhen` 对照目标、连通性、路网和建筑。若后续更新数字，先核对范围与基准期，再修改注册表、测试和本页。实算面积允许一个街坊以内的离散偏差。联系方式、道路图形、人口名册和栅格原件均不作为运行时资产分发。
