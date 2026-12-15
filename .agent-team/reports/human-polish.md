# OMG-HUMAN-003 眼周、发根与手部姿态

以二三期工作区 12b198f3 为基准。实现由 studio-cto 接收手部工作树后集成。独立验收输入为 `67e3c2fb970f51b777c75c67f035fa29ec7949d83cd7ad4706e628b5400e8a65`。在仓库根目录生成可复算的输入摘要。

    (git diff --name-only; git ls-files -o --exclude-standard) |
      grep -E '^(CMakeLists.txt|engine/|game/|shaders/|tools/|tests/|assets/character/human.glb)' |
      sort | xargs sha256sum | sha256sum

## 资产与接口

原始归档、版权、烘焙依赖与参数见[资产清单](../../assets/character/README.md)。在独立输出目录重复烘焙，cmp 逐字节相同。成品 SHA-256 为 `083a4bef24703a4481dbec7815ac68e2b305ccfb315f9a61daa8fbe4c4cccc49`。Khronos glTF Validator 2.0.0-dev.3.10 错误、警告、信息、提示均为 0。独立检查 28 张 PNG 的 CRC、分辨率、拓扑与新增 32 个关节的有效权重。前 13 个通道顺序不变，原有 13 关节模型仍可按原通道驱动。没有修改存档字段或着色器 ABI 12。

## 自动化与复审

- test-engineer 复算 83 个输入文件，检查 17 个 Vulkan 1.3 SPIR-V 模块。在 GCC 15.2、AArch64、llvmpipe LLVM 22.1.3 的无窗口环境运行 10 项，全部通过，用时 291.46 秒。核心与同步验证未报告错误或警告。证据保存在 build/polish/qa.log、qa-full.log、qa-assets.log、qa-final.log。
- 覆盖 gltf_character、xiangzhou.character、xiangzhou.profile、texture.contract、runtime.texture_pbr、runtime.xiangzhou、runtime.walkable、runtime.mesh_residency、runtime.input、runtime.graphics。新增检查包含腕指关节分布、姿态弯曲、UV 接缝、手部三角面相交、细丝根部和透明间隙。抽测站立、步行、坐姿及窄肩形体，未发现手部穿插。未穷举所有体型与步态相位。
- independent-code-reviewer 复查发片两面切线基、法线贴图缺失时的路径、发际线断层、指节变换与测试修正后通过。为在 GCC 15 下按 -Werror 编译全部单元测试，为原有宏断言的条件语句补括号并处理遮蔽变量与缩进警告，保留断言和阈值。

## 六张离屏回读

每张 PNG 均以 1280×720 回读并逐张目视复核。早期短发边条与鬓角间有缝，修订短发片起点及发根覆盖后复拍。六张图均保存在 /tmp。

| PNG | SHA-256 前缀 | 对照结果 |
|---|---|---|
| real_front.png | d29e6ff4f77e | 眼皮红色减弱，眉睫边缘的离散颗粒减少，细梢仍有像素感 |
| real_34.png | 97e6d6cb8a17 | 鬓角连续，短发边缘浅带减弱，前额分界仍明显 |
| real_female.png | 80f77efdb8b3 | 长发宽片拆细，头顶高光连续，局部可辨平行纹与点状边缘 |
| real_bust.png | 90edf4c0daff | 短发贴合，肩颈和衣领未见明显破面 |
| real_full.png | 3f2c7e867eec | 手腕放松、手指向掌侧弯曲，手和裤腿间有空隙 |
| real_street.png | baa90e0d13d7 | 背面可见曲指与长发轮廓，无明显手部断裂 |

## 开销对照

同一构建分别加载旧档和新档，预热 4 帧后用 32 个步态相位测 Model::evaluate。默认参数由 88,014 面变为 88,042 面，中位耗时 13.56 / 13.55 ms，P95 为 14.39 / 14.65 ms。种子 1987 由 88,734 面变为 88,762 面，中位 16.22 / 16.19 ms。单次加载 735 / 879 ms。记录在 build/polish/bench.log。后台并发运行测试和编译，差异不足以推断稳定提速。未测物理 GPU。

## 全库编译和补充回归

开启 GCC 15.2 的 -O2 -Werror 后发现公园选址的局部变量可能未初始化。用 optional 表示尚未选址，在候选地块读取处通过 value() 保证缺失时明确失败。单独编译通过。上述摘要命令在加入 engine/settlement/metro/land_use.cpp 后得到 `df48a2bef8d04a200317b4461251e0d512b7275a5a1f0ea7affcfb95bc9e62bc`，去掉该路径可复算原 83 项输入。独立审查员确认选址、优先级和半径未改动。独立测试工程师复算全部 84 个输入，重编 omg_settlement_tests 后对 Xiangzhou、DistrictParksRetainTheirPathsAndNeighborhoodTreeRoots、SidewalkAndParkCanopiesRespectAccessAndLocalClimate 三项复测通过，见 build/polish/qa-opt-parks.log。

完整的 333 项 GoogleTest 和 foundation 通过。部分测试进程收到 SIGTERM，按未完成用例续跑，结果见 build/polish 下的 unit.log、units-rest.log、units3.log、small.log。

最终 85 项代码、着色器和资产清单摘要为 `1a6147adf11cfaac1c4404a2d1b08741ebb31cddb7a4db05ac2da72c29740bef`。新增 game/highrise/targets.cmake 一项。AArch64 的 GCC 15.2 默认在 -O2 下将乘加收缩为一条指令，与生成器使用的分开舍入不同。高层和混合用途场景的第 4 层标高在逐位比较时偏差 1 ULP。三个测试目标改用与生成库相同的 -ffp-contract=off。没有改动运行时、断言、阈值或种子集合。独立 QA 用原始头文件和三种编译选项复现 1.77636e-15 米的差异，见 build/polish/qa-stair.log。独立审查复核测试私有编译参数及冻结摘要通过。

GCC 15.2 -O2 -DNDEBUG -Werror 新目录构建完成，4 项人物和贴图单元测试复测通过，17 个 SPIR-V 与回读使用的构建逐字节一致。基础 Studio 校验和 12 项工具测试通过。可选的 Codex app-server 检查因本机未信任项目、未加载本地并发上限而未通过，未改动用户信任设置。

## 回归范围与时限

按名称合并多轮 CTest 记录，402 项中的 401 项在原有时限内通过。包含全部单元测试、20 组商业建筑及混合用途场景种子测试、16 个 runtime 用例中的 15 个。补充日志见 build/polish 下的 integration.log、payload.log、export.log、stress.log、stress2.log、other-gpu.log、gpu-rest.log、gpu6.log。核心人物验证和六张回读使用 build/release。后续优化构建用于大场景复测，切换构建没有修改测试断言。

- 本机 Alpine Linux 使用 musl。新构建第一次运行时，llvmpipe 的 LLVM JIT 内部发生段错误。恢复原构建的 -Wl,-z,stack-size=8388608 后正常。优化构建的城市导出和运行时需要与规划库统一浮点收缩规则，在本机构建目录通过 CMake 为 omg_runtime、omg_metropolitan 指定 -ffp-contract=off 后，二者的自定义场景修订号均为 3113645774072851314。上述两个设置仅用于本地验证。
- runtime.civilization 在 CPU 密集任务并发时超时。使用 LP_NUM_THREADS=4 单独复测，原时限内通过，用时 248.94 秒。
- runtime.metropolitan 在原有时限内未完成。优化版的广州边缘路线在 180 秒时中断。临时复制 tests/metro_graphics.py 到 build/polish/software，仅将单进程时限从 180 秒改为 900 秒。以 LP_NUM_THREADS=4 单独执行，完整脚本用时 1081.43 秒，全部断言通过。包括 121 帧穿行、181 帧降落和香洲、广州、南宁各 241 帧的城乡过渡。广州每帧平均 1549.97 毫秒，见 build/polish/metro-large.log 和 clean/metropolitan-captures。仓库中的测试时限保持不变。该项不计入 CTest 原时限通过数。
- 汇总验证日志未发现 Vulkan 验证错误或警告。上述结果只覆盖软件设备。
