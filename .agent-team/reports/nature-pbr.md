# OMG-NATURE-001 植被与岩石验收

基线为 af5a681 上用户已有的扩散生成器工作区。首次读入的同名文件保存在本地 build/nature-base。模型和生成器各在独立工作树实现，主工作区负责渲染接入、性能、画面迭代和集成。候选 d5b436b9dd9d9d2241812af2b58ab827297b4b175c935df6ba38b33ff32838a6 的代码与测试摘要可用以下命令复算。

```bash
sha256sum CMakeLists.txt game/runtime/{civilization_session.cpp,foliage.cpp,foliage.hpp,planet_city.cpp,planet_session.cpp,settlement_landscape.cpp,settlement_landscape.hpp,settlement_view.cpp,settlement_view.hpp,walkable_view.cpp} game/settlement/{walkable_props.cpp,walkable_props.hpp,walkable_targets.cmake} shaders/{lighting/brdf.glsl,material/mesh.frag,shadow/filter.glsl} tests/diffusion_nature.cpp game/runtime/nature_{assets.hpp,meshes.cpp,textures.cpp} | sha256sum
source build/charenv
export CMAKE_BUILD_PARALLEL_LEVEL=2 SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy
cmake --build --preset release
ctest --preset release --no-tests=error -V -R '^Planet|^planet\.|^walkable\.street_geometry$|^diffusion\.(terrain|nature)$|^texture\.contract$|^runtime\.(texture_pbr|planet_unified|planet_unified_m2|environment|planet|xiangzhou)$'
```

## 构建和接口

Alpine Linux AArch64，GCC 15.2，沿用已有 release 缓存，通用标志为 -O0 -DNDEBUG，纹理和扩散推理单元单独 -O3，启用警告转错误。最初编译发现锚点测试直接编译 foliage.cpp，文明测绘绘制也持有旧树冠接口。已统一链接 omg_nature 并通过 Planting::draw 提交。见 build/nature-build6.log。17 个模块经 shader_build.py 构建和反射检查，再逐一以 spirv-val --target-env vulkan1.3 验证并核对 manifest 的摘要，ABI 12。

[网格和材质说明](../../docs/DIFFUSION_WORLD.md#自然物的网格和-pbr-材质)记录了尺寸、LOD、实例、投影和存储开销。CPU 材质全量测试按枚举顺序串接法线、颜色、ORM 的原始字节，在本机相同浮点收缩设置下 -O0 与 -O3 的 SHA-256 均为 0710012ce81863512a443cda80e25ddb82a2374a7ab2fa3695e490ce4d738f97。未验证跨架构数值一致性。贴图量化前的几何和纹理均由本项目生成，无外部导入资源。

## 独立测试与复审

test-engineer 在第一份候选执行 43 项 CPU CTest，含 36 项 Planet、3 项小写 planet、2 项扩散、纹理和行道树布局。初次运行在第 42 项收到终止信号，余下两项单独重跑通过。复核最终候选时，涉及改动的两个测试程序在注册的工作目录及参数下直接复跑共 12 项 GTest 通过，其余 41 项 CTest 所用的七个程序摘要未变。原始记录在 build/nature-qa-summary.log 及 build/nature-qa6-{input.sha256,exec.sha256,after.log,affected.log}。阔叶树主干接缝修订前额外的四瓦片独立探针在 1 和 2 个工作线程、逆序加载、冷热缓存和阴影开关下检查了实例。3,501 个草簇根部无重复，接地最大误差 1.47×10⁻⁷ 米，见 build/nature-qa-probe5.log。

independent-code-reviewer 首次发现夜间行道树透光、近地投影截断和补充草簇未剔除的问题。修订后对上述候选复审通过。太阳高度控制透射环境项，局部阴影边缘衰减，草簇分别按相机与阴影视锥合批。

## Vulkan 验证与画面

使用 Mesa llvmpipe，LLVM 22.1.3，Vulkan API 1.4.354，离屏核心与同步验证。只验证软件设备。首次并行执行香洲和街景回读时收到 SIGTERM，串行重跑。修订阔叶树主干时，重新链接与三项测试启动重叠，子进程执行遇到 PermissionError。最终固定可执行文件后串行执行，记录见 build/nature-final-*.log。

最终六项 Vulkan CTest 全部通过。runtime.planet 耗时 97.29 秒，runtime.environment 100.78 秒，runtime.planet_unified_m2 203.88 秒，runtime.planet_unified 40.46 秒，runtime.xiangzhou 130.60 秒，runtime.texture_pbr 6.03 秒。最终输出中未发现验证错误或 VUID。覆盖 128 组材质轮换、镂空阴影与驱逐、地面步行、跨面流送、昼夜与存档、调查区起降、驾驶、住宅重启和香洲六视角。独立审查在最后一次树叉修改后再次核对了候选。另对最终构建执行 planet.unified_anchor 和 diffusion.nature 两项 CTest，见 build/nature-cpu-final.log。

### 实拍检查

逐张检查了 build/realistic-nature-previews/ 的 01_forest_closeup、02_canopy_detail、03_rock_log_ground 和 04_unified_planet_street_nature。使用相同种子的实际扩散林分，街景使用 --planet --play --xiangzhou-view roam，驾驶约 115 米至测绘地块的行道树旁。四份日志均有核心和同步验证启动记录，未出现 VUID 或验证错误。核对 P6 数据与 PNG 每个像素、尺寸和校验和，结果见 build/nature-pixels.log。

第一轮前景叶片遮住了枝杈，地面过空。第二轮缩小单枝叶片，增加冠层分枝、森林地表材质和补充草簇，并从另一侧检查年轮、苔石和灌丛。额外的岩块近拍见 build/nature-extras/stone.png。树叉特写暴露主干截断的接缝，最终让树干延伸为主枝，将侧枝起点错开，再用相同镜头检查 build/nature-extras/bark.png。主干连接已连续，针叶、阔叶和蕨叶轮廓有透光空隙。远景仍能看出相同树形反复使用。单采样在部分细针叶边缘有锯齿，地表和街区背景仍偏简化，不能据此宣称达到照片级画质。

## 性能

采用已有林地固定机位，未开验证和回读，种子 74821，High，三条 llvmpipe 工作线程。每版独立运行两轮，各 9 帧，略去开头两帧，合计每版 14 个稳定样本。原始数据见 build/nature-{before,final}-{1,2}-prof.csv，统计见 build/nature-performance.log。

```bash
build/release/omg_runtime --headless --planet --terrain-only --site forest --environment 30 --paused \
    --frames 9 --size 1280x720 --planet-stats build/forest.csv --profile build/forest-prof.csv
```

| 统计项 | 原工作区 | 最终候选 |
|---|---:|---:|
| 每帧绘制总次数，含投影与后处理 | 255 | 260 |
| 两轮帧时中位数，毫秒 | 493.977 / 497.588 | 1050.08 / 1052.61 |
| 合并帧时中位数，毫秒 | 495.052 | 1052.115 |
| 合并帧时 P95 和最大值，毫秒 | 529.194 | 1182.26 |
| CPU 更新中位数，毫秒 | 42.550 | 122.846 |
| 前一帧设备耗时中位数，毫秒 | 494.477 | 1051.195 |
| 其中阴影，毫秒 | 85.992 | 170.669 |
| 其中 PBR，毫秒 | 386.915 | 859.287 |
| 受跟踪设备本地内存，字节 | 28,381,712 | 133,332,820 |
| 每轮首个运行帧，毫秒 | 1989.82 / 1980.23 | 3594.61 / 3610.42 |

两版稳定帧都没有网格上传。绘制次数增长约 2%，帧时中位数增加 557.063 毫秒。主要增量在 PBR 区间，CPU 更新与设备工作能够重叠。对比包含网格与视锥变化、草簇、贴图、透光、阴影最小半宽从 70 米调整至 16 米等所有改动，无法单独归因于某个特性。设备内存统计不含 CPU 常驻的贴图副本。未测实体 GPU、桌面呈现或 CachyOS。

## 项目检查

Git 空白检查、Studio 静态校验和 12 项 Python 测试通过。默认 Codex 根目录在沙箱中只读，且当前项目未配置为受信任目录，默认会话无法读取项目并发上限。将 .codex/config.toml 和角色定义复制到构建目录的临时 CODEX_HOME 后，发现 21 项技能、22 个角色、并发上限 3，见 build/nature-studio.log。未更改用户信任设置。
