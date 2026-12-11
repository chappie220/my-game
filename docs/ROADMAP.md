# 验收记录与后续工作

## 本机环境

2026-12-11，CachyOS rolling，内核 7.3.8-1-cachyos-deckify，x86_64。Intel i7-6800K，6 核 12 线程，支持 SSE4.2、AVX、AVX2、FMA、BMI2。SDL 报告系统内存 31904 MiB。主桌面为 Wayland，同时提供 XWayland。构建不启用特定厂商 CPU 指令选项。

Vulkan Loader 1.4.363 枚举出 27 个实例扩展，包括 debug utils、surface、Wayland、XCB 和 Xlib 表面扩展。独立显卡 GTX 1050 Ti 有 4096 MiB 显存，驱动 NVIDIA 580.196.07，设备 API 为 1.4.312；软件设备 llvmpipe 报告 API 1.4.363。运行时请求 Vulkan 1.3、动态渲染、交换链、图形与呈现队列，并检查目标纹理和阴影图格式。支持回读和时间戳分别按表面用途与队列能力判定。

Clang 23.1.5、CMake 4.5.1、Ninja 1.13.2、SDL 3.4.22、GLM 1.0.3、GoogleTest 1.18.0。采用系统 Vulkan Headers、Loader、shaderc 2026.4 及 SPIRV-Tools。通过已配置且验证软件包签名的仓库补装 CMake、Ninja、vulkan-headers、vulkan-validation-layers 及依赖 cppdap、rhash。可运行 `tools/probe-environment.sh` 获取完整 CPU 指令、扩展、驱动与工具清单。

## 范围与状态

| 项目 | 状态 | 验收证据 |
|---|---|---|
| CMake / C++23 工程 | 已实现、已编译、已测试 | Debug / Development / Release / ASan+UBSan / TSan 五种预设构建成功。五个 GLSL 文件均编译为 SPIR-V 并通过 spirv-val |
| 窗口与呈现 | 已实现、已运行、已验证 | 两个 Vulkan 设备分别呈现三角形和材质场景。Khronos 核心与同步验证覆盖创建、绘制、缩放、恢复和析构，未报告 Vulkan 错误 |
| 窗口生命周期 | 已运行、已验证 | 原生 Wayland 实际呈现并回读。KWin 按本次进程 PID 操作窗口并确认最小化/恢复状态，随后由合成器关闭，进程正常退出。XWayland 实际从 960 × 640 改为 720 × 480，观察到最小化/恢复后继续呈现。自动用例投递 SDL 关闭事件，另以窗口管理器关闭请求独立验证正常退出 |
| 应用与输入 | 已实现、已运行、已测试 | 固定步长模拟与可变帧渲染、日志、键盘状态、鼠标拖动、焦点丢失清理。SDL 虚拟手柄验证连接、轴输入、断开，实体手柄待实机测试 |
| ECS / Scene / Camera | 已实现、已编译、已测试并接入 Runtime | 组件增删、实体销毁、过期句柄、运动、范围查询、相机相对坐标及 Vulkan 深度投影 |
| 任务 / 资源 / 内存 | 已实现、已测试 | 就绪任务、前置任务异常传播、退出排空、资源代际、跨存储拒绝、PMR 内存计数。Runtime 使用后台任务准备几何，CPU 资源以句柄保存 |
| 渲染器扩展 | 已实现、已编译、已运行、已验证并目视检查 | 顶点/索引/uniform 缓冲、纹理、采样器、着色器、描述符、三个管线、资源依赖图、D32 深度、粗糙度/金属度材质、相机、平行光、阴影贴图、GPU 时间戳。修复自阴影条纹后，开关阴影使固定视角 2.09% 的像素变化 |
| 性能 | 已采样 | 记录了可复测的帧级 CPU/GPU 计时、窗口重建计时、分配微基准，见 [性能测量](PERFORMANCE.md) |
| 世界坐标 | 分块与局部坐标已实现并测试 | 负坐标分块边界、双精度平移与局部原点有用例 |
| 地质、气候、城市和流送 | 已设计 | 输入、数据顺序和边界验收条件见 [世界生成设计](WORLD_GENERATION.md)。地形、持久化、物理、NPC、经济和可玩区域待实现 |

Debug 桌面配置的 6 项 CTest 全部通过，其中基础系统测试程序执行 9 个 GoogleTest。其余四个预设的 4 项 CPU CTest 均通过。Release 程序与着色器目录搬移后，从另一工作目录启动并呈现成功。构建、回读与原始日志保存在本地被 Git 忽略的 `build/` 下；用于目视验收的两张 PNG 在 `docs/images/`。

## 已知问题

- 完整桌面进程在 LeakSanitizer 下的退出验收仍有问题。NVIDIA/Wayland 的一次运行报告 libdbus 中 1583 字节，独立的 SDL 窗口最小程序也复现 libdbus 调用栈。将卸载前的模块映射与栈地址比对，Wayland 最小程序的调用链经过 Vulkan Loader、NVIDIA GLX / glcore 和 libdbus。X11 路径的完整进程与 SDL 最小程序都报告额外分配；llvmpipe 完整进程另报 112 字节，其栈含已卸载模块。具体外部模块归属仍需分离，当前未设置抑制规则。CPU Sanitizer 测试通过。原始诊断在 `build/evidence/asan-*.log`。
- 当前一帧在途。窗口重建等待设备空闲，一个几何批次覆盖整个演示场景。阴影光锥范围固定。更多物体、复杂覆盖、VRAM 预算和长期运行的上限待测。
- 通用 CTest 使用 X11 的窗口管理器通知来复测最小化/恢复。原生 Wayland 桌面操作另在本机 KWin 上验证，其他合成器待测。

## 下一阶段可执行任务

1. 为 SDL 最小程序固定 ICD、窗口驱动及加载模块符号，逐项归因 LeakSanitizer 各项报告。在同样的桌面与驱动配置上复测 Runtime 退出。
2. 给参考场景的三颗球分配独立实体和网格实例。用前后遮挡、视锥边界和离屏投影者三个固定视角验证每个实例的裁剪与阴影。
3. 以两个相邻地块建立确定性生成原型。将种子、配置版本、块地址作为显式输入，测试逆序、并发和卸载重载生成的共享边与实体 ID。
4. 对磁盘写入加入分块版本与玩家修改层，先验证保存中断和版本迁移，再接入更大区域。

## Phase 2 实机验收与 Phase 3 任务

核心运行时候选 `e2c57fa` 在本机 CachyOS 通过独立 CPU、SDL 和 Vulkan 验收。开发前在 `2629daa` 重跑 6 项 Debug CTest，确认已有窗口、呈现和图像回读。集成后的 36 项 foundation 用例覆盖生命周期回滚、时钟、输入、事件、并发、资源、ECS、层级与相机。最终桌面 LSan 仍报告 1499 字节，固定 NVIDIA ICD 的纯 SDL 最小程序复现同样结果。详细命令、独立反例、图像和边界见 [验收报告](../.agent-team/reports/phase2.md)。

| Phase 3 任务 | 可验证的研发目标 | 前置条件 |
|---|---|---|
| OMG-RENDER-003 | 扩展 Render Graph、GPU 资源上传和按提交完成点回收 | Phase 2 核心 |
| OMG-RENDER-001 | 将参考球拆成可单独裁剪的网格实体，验证离屏投影者 | 现有参考场景 |
| OMG-RENDER-004 | 将独立 Mesh、PBR 材质、多光源和阴影覆盖接入多批次图 | 003 与 001 |
| OMG-RENDER-005 | GPU-driven 提交、LOD、视锥和遮挡剔除、大世界相机相对渲染 | 004 |

执行归属与具体判据见 [任务账本](../.agent-team/tasks.toml)。本阶段保留单帧在途与现有材质测试场景。
