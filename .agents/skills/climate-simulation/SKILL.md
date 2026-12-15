---
name: climate-simulation
description: 处理 OMG 分时气候、昼夜日照、温湿、降水积雪、水量质量守恒与局地环境查询，验证分段重启、区域交界、球面面积加权与时间倍率。
---

# 区域气候与季节

## 适用与边界

- **触发条件**：昼夜与季节相位、温湿与辐照场、降水/蒸发/积雪/径流收支、局地气候采样及与农业/室内的环境交接。
- **不适用**：球面网格寻址与面积度量基础交 `planetary-generation`，地质高程与侵蚀交 `terrain-geology`。
- **真实入口**：[World](../../../engine/environment/world.hpp)（`advance` 按小时推进，`tick` 接秒/倍率/暂停，`local` 按方向与高程取局地值）、[场量与预算](../../../engine/environment/fields.hpp)、[天气](../../../engine/environment/weather.cpp)、[水文](../../../engine/environment/hydrology.cpp)、[区域输入](../../../engine/settlement/region.hpp) 及 [建筑环境](../../../engine/environment/indoor.hpp)。

## 执行流程

1. **确认单位、温标与球面格网面积**：核实当前字段温标与太阳方向/时刻/海陆掩码；使用带球面真实面积的格网（全局格网遵循 [planetary-generation](../planetary-generation/SKILL.md)），在 C++23 数组中维护温度（K）、水汽柱质量（kg/m²）、高程（m）与热通量（W/m²），修改格网时按真实球面面积重算守恒量。
2. **能量平衡与海陆差异建模**：以净吸收辐照、长波散失与横向热交换除以单位面积热容更新温度；海陆采用区分热容与反照率，高程递减率与温度基准保持一致，并明确近似假设与参数有效域。
3. **格面守恒型水汽平流与独立收支**：每条共享格面一次性计算有向平流质量通量，相邻两格取反号并按各自面积更新（上风格式 + 双缓冲）；由最大出流比例 / CFL 条件定固定步长或稳定子步，保证水汽非负。蒸发、凝结、降雪、径流分项记账，地形抬升驱动降水响应。
4. **确定性并行与尺度解耦**：`N` 格 `E` 面单步遍历 `O(N+E)`；并行计算格面通量，再按确定顺序按格聚合更新，避免共享边并发原地写。降采样给地质与生态采用面积加权；快进设追赶预算与误差承诺，依赖历史状态的长期演进须保留版本化状态或重放日志。

## 质量检查与验收

- 运行气候、天气、水文与整年运行回归：
  ```bash
  ctest --preset release --no-tests=error -R '^(Weather|Hydrology|Indoor|Environment|environment[.]year)'
  ```
- 以同一初态对照逐时、分段、暂停重启与 [整年运行](../../../tests/environment_year.py) 的水量残差、极值与季节相位。
- 验证均匀周期格零通量不变、闭边界总水量守恒与水汽非负、开边界通量、极夜无直射、山脊迎背风差异、海陆热响应、反序/并行/重启一致性，以及非有限输入、非法面积、超预算快进与任务失败降级诊断。

## 常见错误

- 把相对湿度而非水汽柱质量当作守恒量传输。
- 忽略非等面积球面格权重，或在相邻两格独立重复计算同一格面通量破坏守恒。
- 令气候积分步长随渲染帧率浮动，或将日周期气候均值混作瞬时局地天气。

## 参考资料

- [climlab 能量平衡模型](https://github.com/climlab/climlab/blob/fcbde377d131d98b05e2e9d0729d9a22ec60bd18/climlab/model/ebm.py)
- [climlab 的模型测试](https://github.com/climlab/climlab/blob/fcbde377d131d98b05e2e9d0729d9a22ec60bd18/climlab/tests/test_ebm.py)
- [NOAA 有限体积立方球面](https://www.gfdl.noaa.gov/fv3/)
