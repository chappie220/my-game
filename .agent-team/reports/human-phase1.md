# OMG-HUMAN-001 人物渲染一期验收

基准为 681d7cea9cbc0b8156d0d7e4712c321c5b240654fc5de6b26089e3fddf0a8211。studio-cto 负责单一工作区的实现、测试夹具与文档。独立执行者在同一工作区只读验收。候选源码摘要为 c24b061401c749dadee09b9ac694560329772696b5255747ada6390b66b01b40。复算时排除文档与账本。

    (git diff --name-only 681d7ce; git ls-files -o --exclude-standard) | grep -E '^(CMakeLists.txt|engine/|game/|shaders/|tools/|tests/)' | sort | xargs sha256sum | sha256sum

## 构建与接口

在 Alpine 3.24 ARM64、GCC 15.2、CMake 4.2、Ninja 兼容的 samu、SDL3、GoogleTest 1.17、shaderc 2026.1 和 SPIRV-Tools 1.4.341 上执行。主机约 2 GiB 内存。使用本机 GCC 覆盖 release 预设中的 Clang，启用 OMG_GRAPHICS_TESTS。构建目录和临时依赖均未纳入版本控制。

- 从空目录配置 build/clean，设置 CMAKE_COMPILE_WARNING_AS_ERROR=ON、CMAKE_CXX_FLAGS_RELEASE="-O0 -DNDEBUG"。构建进程中断后在同一目录继续，omg_runtime、omg_texture_tests 全部编译链接，零警告。最初构建发现 access、buildings、roads 共四条同名遮蔽警告，已局部改名。Material 新增共享指针后，metro_display 的常量材质表改用 const。
- 图形回归使用 build/release，配置相同，最终香洲与步行回归给住宅推理和网格生成的 dit.cpp、sdf_dc.cpp 单独开启 -O2。两目录的 ABI 11 清单完全一致，SHA-256 为 119dadd9d21a453761f7620084b2bef31931e806f9cc55807c3e3d9f13f46f75。
- 推送常量保留 128 B。默认集合继续绑定程序纹理。贴图参数、颜色空间、透明裁剪和皮肤扩散的约束见[渲染说明](../../docs/RENDERING.md)。

## 独立验收

test-engineer 复算候选摘要，执行 omg_texture_tests，五项通过。核对清单哈希和各模块的 SPIR-V 反汇编，17 个模块均通过 Vulkan 1.3 验证。mesh.frag 与 home.frag 不含丢弃，三个 mesh 片元变体均使用 binding 7。日志为 build/qa-final.log。主会话另用 PCF 半径 0 重建全部模块并运行同一测试，五项通过。

independent-code-reviewer 初审发现单采样阴影断言、眼睛粗糙度、玻璃后皮肤覆盖、LOD 与哈希相关性、实例 UV 一致性问题。修复后复审最终候选通过。测试将半透明阴影改为跨像素积分，并覆盖 128 组资源整体替换及第 129 组显式拒绝。初测把深度台阶的环境遮蔽误计为光照串色，修订后固定几何，切换相邻发光面亮度并比较边界像素。

## 离屏验证

使用 llvmpipe LLVM 22.1.3，Vulkan 1.4.354，开启 Khronos 核心和同步验证。目视检查 768×512 角色编辑器和街景回读。角色仍使用原有程序材质，贴图、哈希裁剪与投影使用合成测试图验证。未验证独立显卡、原生窗口、缺少线性 blit 的设备或 CachyOS 环境。

运行 tests/xiangzhou_graphics.py，六幅回读互不相同。creator、street、drive、quest、aerial、audit 分别有 11、222、271、91、190、292 次绘制。任务审计确认 coffee、office、drive 均完成，覆盖四种建筑。角色和街景的最终 PPM SHA-256 前缀分别为 88c7c8f6cf1b 和 e88707a8865d。tests/walkable_graphics.py 的四个视角、五幅回读通过，覆盖混合楼与独栋住宅。两组日志均无 Vulkan 验证错误。

    cmake --preset release -DOMG_GRAPHICS_TESTS=ON
    cmake --build --preset release --target omg_runtime omg_texture_tests omg_mesh_tests omg_graph_tests
    ctest --preset release --no-tests=error -R '^texture\.contract$|^runtime\.(graphics|mesh_residency|texture_pbr|walkable|xiangzhou)$|^Visibility\.|^RenderGraph\.|^MeshRanges\.'

定向 CTest 中渲染图、可见性、网格区间、材质、离屏贴图、网格驻留与步行共 19 项通过。随后运行通用图形项时外层进程收到 SIGTERM，单独重跑 runtime.graphics 通过（29.19 秒），包括投影、画外投影者、远原点、虚拟窗口尺寸切换及资源替换。香洲脚本单独执行。没有跑整个仓库的 CTest 或消毒器。

## 性能烟测

比较工作区既有的基线运行程序和候选，确认从基准提交重建的 14 个着色器清单与基线逐字节一致。参考场景命令使用 --headless --validation --frames 9 --size 512x320 --profile 和 --capture，按基线、候选、候选、基线顺序运行。每次去掉前三行预热，每组 12 个时间戳样本。软件驱动上整帧时间中位数为 166.30 / 159.90 ms，PBR 为 98.22 / 95.53 ms。两组均为 24 次绘制，稳定后设备本地分配从 6,602,140 增至 6,602,204 字节。此对照只覆盖旧场景默认路径，不能推断实际显卡性能或人物特写的扩散成本。

## 工程检查

git diff --check、python3 tools/validate_studio.py 和 12 项 test_studio.py 测试通过。附加的 --codex --codex-roles 探测先遇到只读数据库，在可写环境重试后发现本机 CLI 未信任项目目录，未加载项目并发上限，因此未验原生角色目录。未修改用户信任设置。独立 QA 与审查由当前会话按角色说明分派。
