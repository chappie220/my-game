---
name: performance-analysis
description: "用可复现采样定位 OMG 的 CPU、GPU、内存和流送瓶颈，比较改动前后帧时、吞吐量、尾延迟和占用。"
---

# 性能分析

## 适用范围与约束

用于定位慢帧、吞吐降低、GPU 饱和、内存或流送回归，以及制定验收预算。单纯实现视觉修复或验证确定性时先使用对应技能。CachyOS 原生测量，保留 Clang/CMake 预设、设备/驱动、窗口后端、分辨率和场景配置，每组只改变一个相关变量。

按工作负载选入口。行星看 [planet_bench](../../../tools/planet_bench.py)，环境看 [整年基准](../../../tools/environment_bench.cpp)，区域看 [settlement_bench](../../../tools/settlement_bench.cpp)，都市圈用 [规划导出](../../../tools/metropolitan.cpp) 与 [绘制](../../../game/runtime/metro_display.cpp) 分开测。`previous_shadow_ms` 与 `previous_pbr_ms` 属于已有 GPU 区间。`mesh_upload_ms`、`uploads` 结合页面就绪时间定位换区尖峰。`device_local_bytes` 只覆盖受追踪的设备本地分配，不能替代显卡总占用。按块数、字节和延迟分别报驻留与周转成本。

## 工作流程和实现指导

1. 写明怀疑的量和验证条件。固定提交、驱动、随机种子、镜头、窗口尺寸、呈现模式和加载阶段；运行至少数轮相同负载。声明预热样本数与冷加载场景，记录原始 CSV 和环境。显著波动时排查 CPU 调频、后台负载、磁盘缓存、合成器和回读。
2. 用 [FrameProfile](../../../game/runtime/profile.hpp) 及 [性能文档](../../../docs/PERFORMANCE.md) 获取基线。Release 配置采样，关闭验证和截图。默认无头测量并写入构建目录。记录离屏目标和场景分配。桌面历史样本含呈现等待，不与离屏耗时直接求加速比。

   ```bash
   cmake --preset release
   cmake --build --preset release
   ./build/release/omg_runtime --headless --frames 240 --profile build/release/frames.csv
   ./build/release/omg_memory_bench
   ```
3. 区分 `update_ms`、`draw_wall_ms` 与 `previous_gpu_ms`。draw 墙钟含可能的 fence 等待、获取图像与提交；上一完成提交的 GPU 样本按上一成功提交归属对齐，确认是否存在未呈现提交或重建造成的错位。负值按缺失处理，GPU 与 CPU 时间可以重叠。比较中位数、p95、最大值、样本数与通过率，保留重复采样之间的波动。精确分位数可对 N 个样本排序，时间 O(N log N)，空间 O(N) 保存样本。
4. 首先把症状归到运行阶段，再加探针。GPU 耗时先改变分辨率或通道开关并检查计时范围，再用单通道时间戳或按需要评估 RenderDoc/Tracy。CPU 峰值分解为运行、等待、分配与 I/O；分别记录工作线程并行度、在途请求和队列耗时。内存同时观察 RSS、受测 PMR 分配和设备内存，不同来源分别报告。
5. 选取会降低该瓶颈的改动，随后重复同一基线并运行正确性回归。若吞吐改善伴随尾延迟或峰值内存恶化，把各自的量和阈值都写入证据。

## 质量检查和验收

- 证据包含命令、原始样本路径、样本筛选、设备、输入、重复次数和前后差值。标记软件驱动与真实目标 GPU 的结果。
- 质量门槛随任务定义。只有测到与噪声可区分的变化且原有正确性通过时，才能报告改进。冷缓存、错误与资源压力路径按任务验收要求单独记录。
- 常见错误包括从单次平均 FPS 下结论、把墙钟等待当作计算、汇总不同设备的分位数，以及在基准中加上同步截图。

## 参考资料

- [Awesome Gamedev 的性能诊断和预算](https://github.com/gamedev-skills/awesome-gamedev-agent-skills/blob/38c4a0267b7fc7e454a53186992ba30d209f04ac/skills/disciplines/performance-optimization/references/profiling-and-budgets.md)。
- [Tracy 的 Vulkan 分区与采集接口](https://github.com/wolfpld/tracy/blob/74af82a55a5a51318b57f5bc7cf32716311029c7/public/tracy/TracyVulkan.hpp)。使用前评估对构建和运行时的影响。
