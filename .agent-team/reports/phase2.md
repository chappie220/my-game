# Phase 2 核心运行时验收

基线 `2629daa`，实现与独立验收候选 `e2c57fa02a172f88cb0f338eadc7975b81e90604`。工作区起始分支为 `codex/omg-ai-game-studio`，开始时干净。模块负责人在独立 worktree 提交代码，主工作区按文件范围接收补丁并集成。未执行分支合并或远端推送。

| 责任 | 实际执行者或候选 | 交付 |
|---|---|---|
| CTO、Runtime、跨模块接口 | 主会话 | Application、时间、事件接入、CMake、运行链路与修复 |
| Engine Architect / ECS | engine-architect，f0e64ac | 实体与查询、世界变换、场景域、两类 Vulkan 相机投影 |
| C++ Systems / Resource | cpp-systems-engineer，152efb0 | 跟踪分配器、任务池和 CPU 异步资源目录 |
| 输入与平台 | gameplay-engineer，cf55160 | 映射、SDL 采集、作用域派发、窗口焦点验证 |
| 性能 | performance-engineer，b1f9055 | 基准程序、旧基线和模块候选对照；主工作区在最终候选复测 |
| 独立 QA | test-engineer | 独立构建、并发压力、故障注入、Vulkan 回读及外部 LSan 对照 |
| 独立审查 | independent-code-reviewer | 修复前后用同一反例复核，另独立编译运行 21 个 CPU 用例 |

## 构建与测试

CachyOS x86_64、i7-6800K、Clang 23.1.5、C++23、SDL 3.4.22、GTX 1050 Ti，NVIDIA 580.196.07。原生 Wayland 呈现；窗口最小化和恢复生命周期用例使用 X11/XWayland。构建与测试命令如下。

```sh
cmake --preset debug -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset debug
ctest --preset debug --output-on-failure
for preset in asan tsan release dev; do
    cmake --preset "$preset"
    cmake --build --preset "$preset"
    ctest --preset "$preset" --output-on-failure
done
build/tsan/omg_foundation_tests --gtest_filter='Scheduler.*:ResourceManager.*:Tasks.*' --gtest_repeat=25
```

- Debug 6/6 项 CTest 通过，包括 36 个基础用例、渲染图和可见性用例、SDL 虚拟手柄与 GPU 回读。ASan/UBSan、TSan、Release、Development 均构建成功，各自 CPU CTest 4/4 通过。TSan 压力子集 10 项 × 25 轮通过。实体手柄未实测。
- 独立 QA 在初版中复现工作线程内合法嵌套池析构触发 abort。最终版本按工作池归属判定关闭调用，原复现正常返回。资源路径复现覆盖符号链接加 `..` 的两个真实文件。层级复现覆盖移除及恢复父 Transform，中途查询不改变最终世界位置。
- 真实 Runtime 指定无法打开的 profile 文件，在初始化 Vulkan 后启动失败，返回码 1，保留文件错误；清理过程未观察到 VUID。生命周期注入测试另覆盖初始化、启动、事件轮询、更新和渲染抛异常，确认每条路径仅关闭一次。
- 四次各呈现六帧的验证层运行取得三角形、参考场景、正交投影和关闭阴影四组回读。人工检查三颗球、地面、投影尺度和接触阴影。透视与正交有 39.55% 的像素通道最大差超过 10；阴影开关有 2.09% 超过 5。窗口流程呈现 11 帧，依次验证输入、失焦、缩放、最小化、恢复和关闭。单独以 Release、30 FPS 上限、半速模拟呈现 12 帧，平均墙钟 33.447 ms/帧。
- 可复算的 CPU 基准和原始 CSV 位置见 [性能记录](../../docs/PERFORMANCE.md)。当前实体注册、单批次绘制和集中式任务队列的扩展边界分别记录在专业文档中。

![同一次验收的透视、正交、三角形及关闭阴影回读](../../docs/images/core-runtime.png)

## 桌面 LeakSanitizer

在 `SDL_VIDEO_DRIVER=wayland` 和 `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/nvidia_icd.json` 下，基线完整进程报告 1539 B，最终候选呈现六帧后报告 1499 B / 3 笔，返回码 1。独立纯 SDL Vulkan 窗口程序同样报告 1499 B / 3 笔。直接泄漏 184 B，最终栈指向 libdbus；最小程序卸载前 maps 与栈关联到 SDL、Vulkan Loader、NVIDIA GLX/glcore 和 libdbus。保留外部栈诊断，无抑制。桌面完整进程的 LSan 零泄漏验收仍未通过。

独立 QA 原始日志已在本机归档至 `build/evidence/retired/phase2-qa/evidence/final/`，基线和最小复现位于其父目录。记录包括各预设执行清单、250 次并发用例、失败启动、完整 LSan 输出与回读拼图。审查及 CPU Sanitizer 对同一代码候选签核。
