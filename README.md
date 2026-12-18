# Oh My Game

OMG 是以 C++23 和 SDL3 实现的独立引擎。默认使用 Vulkan 1.3，Windows 还可选择[原生 Direct3D 12](#windows-原生-dx12)。当前可在程序化行星上从全球交通和农业网络进入多中心城市，按需生成街坊、住宅、公共空间与农田。

## 角色工作室

运行 `build/release/omg_runtime --character-creator` 编辑人物。香洲街区与工作室共用 [hm08 人物和内嵌贴图](assets/character/README.md)。[角色接入说明](docs/XIANGZHOU_PLAYABLE.md)列出自定义 GLB 的约定和离屏回读命令。

## 步行进屋

[构建 Release](#cachyos-构建与运行) 后，先用无头模式看一扇半开的住宅门。

```sh
build/release/omg_runtime --headless --play --frames 1 --route ajar \
  --building 16419026036488439445 --size 1440x900 --hour 18.35 \
  --no-hud --capture build/entrance.ppm
```

![从街面推开住宅门，门廊灯透过门隙照亮门厅](docs/images/interiors/entry.png)

手动游玩用 `build/release/omg_runtime --play --home-state build/neighborhood.home`。WASD 行走，左键拖动或方向键转头，E 操作门窗或按门铃，滚轮调开度。在屋内对准关好的大门按 F 反锁或解锁，住宅门可按住右键看猫眼。H 显示帮助。街区步行可用 `--settlement study-xiangzhou`，都市圈巡览仍使用独立镜头。详见[室内、回放和存档](docs/INTERIORS.md)。

## 大都市巡览

自动图形测试和截图请用[无头模式](docs/METROPOLITAN.md#先用无头模式核对结果)。例如 `build/release/omg_runtime --headless --fps 30 --frames 6 --settlement metro-xiangzhou --city-view street --capture build/xiangzhou.ppm` 会直接保存 Vulkan 回读，不在桌面创建窗口。

### 手动进入城市

[构建 Release](#cachyos-构建与运行) 后，运行 `build/release/omg_runtime --settlement metro-guangzhou`。按 2 看天际线，4 看街道，Page Up 和 Page Down 换城区，0 回到全域。用 `--settlement metro-xiangzhou --city-view bridge` 查看香洲式海湾。两地采用不同的统计范围、地形与气候。

![广州级样区的天际线](docs/images/metro/guangzhou-skyline.png)

用 `build/release/omg_metropolitan guangzhou build/gz` 导出离线地图，在浏览器打开 `build/gz/index.html`。广州级样区建成区实算 1,431.99 km²，连续主城 1,404.36 km²。参阅[十四个都市圈样区与七图层图集](docs/METROPOLITAN.md)、[九个具名地区的统计来源](docs/METRO_REFERENCES.md)以及[性能测量](docs/PERFORMANCE.md)。

## 整球与局部测区

运行 `./build/release/omg_runtime --settlement global` 查看[全球多区域聚落](docs/MULTI_REGION.md)。左右方向键切换城市、城镇、村庄和农场，回车进入最近聚落，空格回到整球，数字键 0 至 6 切换图层。运行 `./build/release/omg_civilization atlas build/world` 后打开 `build/world/index.html`，查看六张地图、区域状态与未建原因。

![整球区域交通与聚落](docs/images/multi-region/world.png)

用 `./build/release/omg_runtime --settlement study-xiangzhou` 查看沿海样区，或用 `./build/release/omg_civilization inspect >build/civilization.html` 打开分层检查器。[十四个局部勘测样区和实机图集](docs/STUDY_INDEX.md)可重生成。[开发与验收记录](.agent-team/reports/phase6.md)列出模型精度和未覆盖的场景。


使用 `./build/release/omg_runtime --environment 30 --site walk` 进入有昼夜与植被的环境预览。参见[模拟、存档与离线地图](docs/ENVIRONMENT.md)。

![环境预览](docs/images/environment-walk.png)

使用 `./build/debug/omg_runtime --planet --site globe` 查看整球，或用 `--site walk` 进入地面。详见[行星运行时、操作与复现](docs/WORLD_GENERATION.md)。

![行星运行时](docs/images/planet-globe.png)

![GTX 1050 Ti 上的 GPU 帧回读](docs/images/phase3.png)

## Windows 原生 DX12

在 x64 Developer PowerShell 中使用 CMake 3.25+、Ninja、支持 C++23 的近期 MSVC、Windows SDK 和 Python 3。准备 SDL3 3.2+、GLM、json-c、zlib、libpng 1.6+、GoogleTest 的 x64 Release 开发包。使用自定义安装目录时，配置命令加上 `-DCMAKE_PREFIX_PATH=依赖安装目录`。动态构建的依赖 DLL 要在可执行文件旁或 PATH 内。

确保 PATH 中有 `glslc`、`spirv-val`、`spirv-dis`、`spirv-cross` 和 `dxc`。前四个可由 Vulkan SDK 提供。DX12 构建不链接 Vulkan，运行时只加载生成的 DXIL。多个 DXC 并存时，可用 `-DDXC="完整路径/dxc.exe"` 指定 Windows SDK 版本。

```powershell
cmake --preset dx12
cmake --build --preset dx12
ctest --preset dx12 --no-tests=error
.\build\dx12\omg_runtime.exe --headless --frames 6 --capture build/dx12/scene.ppm
.\build\dx12\omg_runtime.exe --play
```

最后一条启动交互窗口。设备需支持 Shader Model 6.0，预设中的 GPU 测试以无头方式运行，使用 Windows 可选功能“图形工具”中的 D3D12 调试层。自定义配置使用 `-DOMG_RHI=DX12`。仅构建运行时可关闭 `BUILD_TESTING` 并指定目标 `omg_runtime`。后端在构建时选定，建议与 Vulkan 使用不同构建目录。详见[渲染设计](docs/RENDERING.md#direct3d-12)。

## CachyOS 构建与运行

在已配置 Vulkan 驱动的 CachyOS 上安装工具和开发库。使用系统包提供的 Loader、头文件与着色器工具。

```bash
sudo pacman -S --needed clang compiler-rt cmake ninja sdl3 vulkan-headers vulkan-icd-loader vulkan-tools vulkan-validation-layers shaderc spirv-tools glm gtest python json-c libpng
tools/probe-environment.sh
cmake --preset debug -DOMG_GRAPHICS_TESTS=ON
cmake --build --preset debug
ctest --preset debug
./build/debug/omg_runtime --headless --validation --frames 6 --capture build/debug/check.ppm
```

手动运行 `./build/debug/omg_runtime` 打开交互窗口，默认显示材质球。W/A/S/D 或手柄左摇杆移动相机，按住鼠标左键水平拖动转向，Tab 切换三角形，Esc 或窗口关闭按钮退出。可执行文件与同级 `shaders/` 目录可一起移动。使用 `--frames 60` 限定成功呈现帧数，`--capture frame.ppm` 回读一帧，`--triangle` 启动三角形模式，`--no-shadows` 用于阴影对照。`--orthographic` 切换正交投影，`--fps 30` 限制呈现循环，`--time-scale 0.5` 以半速推进模拟，`--paused` 暂停固定步。

`debug`、`dev`、`release`、`asan` 和 `tsan` 均有配置、构建与测试预设。每个预设使用独立的构建目录。例如运行下面的内存安全测试。

```bash
cmake --preset asan
cmake --build --preset asan
ctest --preset asan
```

默认 CTest 运行 CPU 用例。加 `-DOMG_GRAPHICS_TESTS=ON` 后，运行 `ctest --preset debug -L gpu --no-tests=error` 可执行无头图形回归。需要 Python 3、兼容 Vulkan 1.3 的设备与验证层，无需桌面服务、虚拟显示器或呈现队列。CTest 清除 X11 与 Wayland 连接变量，SDL 使用进程内的 dummy 驱动。图形测试、批量图集和性能工具都走离屏路径。图像和日志保存在各构建目录的 `captures/`、`metropolitan-captures/` 等子目录。

自动运行时使用 `--headless --frames N`。旧参数 `--hidden` 等效。可加 `--fps 30` 限制负载。无头测试可验证渲染、像素回读、尺寸变化与模拟的暂停及恢复事件。桌面窗口管理、交换链和显示延迟需要单独验证，见[渲染说明](docs/RENDERING.md)。

## 依赖用途

| 依赖 | 用途 |
|---|---|
| Clang / compiler-rt、CMake、Ninja | C++23 编译、诊断、构建预设和 Sanitizer |
| SDL3（Zlib） | 窗口、输入、系统事件、Surface、门声播放和资源路径 |
| 可选 FreeType 和 Fontconfig | 解析本机字体和绘制步行提示。缺少依赖或中文字形时使用内置英文点阵 |
| Vulkan Loader / Headers（Loader 为 Apache-2.0，Headers 为 Apache-2.0 或 MIT） | 系统图形 API 与设备分派 |
| json-c（MIT）、libpng（PNG Reference Library License） | GLB 元数据和内嵌 PNG 解码，形变、蒙皮与材质绑定由 OMG 实现 |
| GLM（MIT） | 相机、坐标变换与材质向量 |
| shaderc、SPIRV-Tools（Apache-2.0） | 构建期 GLSL 编译、SPIR-V 验证与反汇编，Python 3 标准库执行接口检查 |
| GoogleTest（BSD-3-Clause） | 测试目标 |
| Khronos Validation Layers、vulkan-tools | 开发期 API/同步检查和硬件探测 |

## 工程资料

- [模块依赖与线程模型](docs/ARCHITECTURE.md)
- [核心运行时设计](docs/ENGINE_DESIGN.md)
- [Phase 2 独立验收](.agent-team/reports/phase2.md)
- [Phase 3 渲染验收](.agent-team/reports/phase3.md)
- [渲染路径与同步](docs/RENDERING.md)
- [世界生成设计](docs/WORLD_GENERATION.md)
- [性能测量与复测方法](docs/PERFORMANCE.md)
- [验收状态、已知限制与下一步](docs/ROADMAP.md)

## AI Game Studio

跨模块任务从 [OMG Skill Router](.agents/skills/omg-skill-router/SKILL.md) 进入。团队运作与 Worktree 见 [Studio 手册](.agent-team/TEAM.md)，开源选型与许可证见 [研究报告](docs/studio/open-source-research.md)。

    python3 tools/validate_studio.py --board
    python3 tools/validate_studio.py --codex
