---
name: performance-analysis
description: 用可复现采样定位 OMG 的 CPU、GPU、内存和流送瓶颈，对比改动前后帧时、吞吐量、尾延迟与占用。纯视觉或正确性修复请先用对应专业技能。
---

# 性能分析

## 适用与边界

- **触发条件**：定位慢帧、吞吐回归、GPU 饱和、内存/VRAM 峰值、流送换区尖峰或制定任务性能预算。
- **不适用**：单纯视觉缺陷修复或确定性逻辑排查，先由对应系统技能定位。
- **按负载选入口**：行星用 [planet_bench](../../../tools/planet_bench.py)，环境用 [整年基准](../../../tools/environment_bench.cpp)，区域用 [settlement_bench](../../../tools/settlement_bench.cpp)，都市圈用 [规划导出](../../../tools/metropolitan.cpp) 与 [绘制](../../../game/runtime/metro_display.cpp) 分开测。

## 执行流程

1. **锁定单一变量与基线环境**：固定提交哈希、Clang/CMake 预设、驱动、随机种子、镜头、分辨率、呈现模式与加载阶段；运行多轮相同负载并声明预热帧数与冷/热加载条件，保留原始 CSV。若波动显著，先排查 CPU 调频、后台负载、磁盘缓存、合成器与同步回读。
2. **Release 无头采集基线**：对照 [FrameProfile](../../../game/runtime/profile.hpp) 与 [性能文档](../../../docs/PERFORMANCE.md)，在 Release 预设下关闭验证层和截图采样：
   ```bash
   cmake --preset release && cmake --build --preset release
   ./build/release/omg_runtime --headless --frames 240 --profile build/release/frames.csv
   ./build/release/omg_memory_bench
   ```
   桌面样本含呈现等待，禁止与离屏样本直接求加速比。
3. **正确拆解帧时与占用指标**：
   - 区分 `update_ms`、`draw_wall_ms`（含 fence 等待/取图/提交）与 `previous_gpu_ms`（归属上一成功提交，负值视为缺失，GPU/CPU 可重叠）。
   - `previous_shadow_ms` 与 `previous_pbr_ms` 用于定位已有 GPU 区间；`mesh_upload_ms`、`uploads` 结合页面就绪时间定位换区尖峰；`device_local_bytes` 仅统计受追踪设备本地分配，不能替代总 VRAM。
   - 对 N 样本排序输出中位数、p95、最大值、样本数与多轮波动（`O(N log N)` 时间、`O(N)` 空间）。
4. **先阶段归因再加探针**：GPU 侧先通过分辨率与通道开关定位区间，再评估单通道时间戳或 RenderDoc/Tracy；CPU 侧拆解计算、等待、分配与 I/O，分别记录线程并行度、在途请求与队列耗时；内存按 RSS、受测 PMR 与设备内存分别报告。
5. **实施最小针对改动并复测**：落地改动后在同基线重采并跑通正确性回归；若吞吐提升伴随尾延迟或峰值内存恶化，必须同时报告各自数值与阈值。

## 质量检查与验收

- 证据须包含精确命令、原始样本路径、设备/驱动（明确区分软件驱动与真实 GPU）、重复次数、前后差值及正确性回归结果。
- 仅当变化显著超过测量噪声且无正确性回归时才可宣称性能改进；冷缓存、错误与资源压力路径按任务要求单列。

## 常见错误

- 凭单次平均 FPS 下结论，忽略 p95/最大值与多轮抖动。
- 把 `draw_wall_ms` 中的等待时间误当作 CPU 计算或 GPU 渲染耗时。
- 混用不同设备、预设或离屏/桌面样本的分位数求对比。
- 在性能基准运行期间开启验证层或同步截图回读。

## 参考资料

- [Awesome Gamedev 的性能诊断和预算](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/performance-optimization/references/profiling-and-budgets.md)
- [Tracy 的 Vulkan 分区与采集接口](https://github.com/wolfpld/tracy/blob/74af82a55a5a51318b57f5bc7cf32716311029c7/public/tracy/TracyVulkan.hpp)
