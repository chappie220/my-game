# OMG-HUMAN-002 人物资产与运行时验收

基准为 681d7cea9cbc0b8156d0d7e4712c321c5b240654fc5de6b26089e3fddf0a8211 加一期工作区。候选快照包含一期改动、二三期源码、夹具、构建脚本与成品 GLB，不含文档和构建输出。

    (git diff --name-only; git ls-files -o --exclude-standard) | grep -E '^(CMakeLists.txt|engine/|game/|shaders/|tools/|tests/|assets/character/human.glb)' | sort | xargs sha256sum | sha256sum

结果为 `12b198f340a7adfa11fd20ac9fb8c176e3d4bd1e7a26c262db73adc8c8531bd1`。studio-cto 在主工作区负责烘焙、骨骼、着色、运行时接入、视图、构建与文档。cpp-systems-engineer 在 codex/omg-glb 交付导入器与夹具，gameplay-engineer 在 codex/omg-creator 交付参数、存档与角色测试。主工作区按文件接收并修订，未合并或推送分支。

## 构建和检查

Alpine Linux 3.24 aarch64、GCC 15.2、CMake 4.2、samu、GLM、json-c 0.18、libpng 1.6.59。使用已有 release 构建目录，开启 `CMAKE_COMPILE_WARNING_AS_ERROR=ON`、`OMG_GRAPHICS_TESTS=ON`，内存限制下默认使用 -O0 -DNDEBUG，住宅 dit、sdf_dc 及 gltf_character、model 单独 -O2。初次在实现期间并行构建时链接读取了尚未写完的 model 对象，重新编译该目标后成功。最后的目标构建日志为 build/char-final.log、build/char-polish.log 和 build/char-final2.log。17 个 ABI 12 的 SPIR-V 模块通过 Vulkan 1.3 验证。未验证 CachyOS、Clang、桌面交换链、独显或完整仓库测试集。

    cmake --preset release -DCMAKE_COMPILE_WARNING_AS_ERROR=ON -DOMG_GRAPHICS_TESTS=ON
    cmake --build --preset release --target omg_runtime omg_gltf_character_tests omg_xiangzhou_character_tests omg_xiangzhou_profile_tests omg_texture_tests
    ctest --preset release --no-tests=error --output-on-failure -R '^(gltf_character|xiangzhou\.(profile|character)|texture.contract|runtime.texture_pbr|runtime.walkable|runtime.xiangzhou)$'
    python3 tools/capture_character.py build/release/omg_runtime

## 成品与复核

[来源、许可和重建命令](../../assets/character/README.md)记录两个 Git 提交以及独立 CC0 系统压缩包的摘要。human.glb 为 20,062,964 字节，SHA-256 为 `c74a4902edc7705c3ae49a1d0610eb4bd37b9678c4f82ddc1227d6dc8b878d6e`。Khronos glTF Validator 2.0.0-dev.3.10 在 build/bake7.log 中报告错误、警告、信息和提示均为零。28 张内嵌图解码为 148 MiB RGBA8。单次零值角色为 88,014 三角形，16 个部件合计 112,502 三角形，含互斥的发型与胡须。下表按实际索引计数。

| 部件 | 三角形 |
|---|---:|
| 可见皮肤 | 67,728 |
| 两眼 | 4,136 |
| 眉与睫毛 | 768 + 1,472 |
| 上衣、长裤、运动鞋 | 5,456 + 1,712 + 3,064 |
| 发型 0 至 5 | 3,678 / 1,050 / 8,474 / 4,108 / 5,352 / 3,344 |
| 三档胡须 | 每档 720 |

independent-code-reviewer 早期发现骨架缺少共同根节点、遮罩误删部分手部 UV、胡须绕序、虹膜色调、独立 AO 与 MR 贴图通道以及测试误选自定义资产等问题。修订后按上述快照复核通过。权重各行和为 255，无效槽位归零，三组胡须绕序、皮肤 UV、虹膜灰度和裁剪样本标记均已复核。独立测试检查了每张 PNG 的块校验和与 SPIR-V。

## 六幅离屏图

初次对照发现睫毛结块、发根锯齿、上衣残留标记和前臂过度弯曲。更换眉睫资源，修订曝光和三点局域光、织纹、皮肤细节、发片方位与近深度混合，再次回读。最终脚本在第 2 幅后收到 SIGTERM，续跑其余四幅。build/char-portraits3.log 和 build/char-portraits4.log 合计六次有效的 1280×720 校验回读。所有 PNG 均逐张目视检查。

| /tmp 文件 | SHA-256 前缀 | 观察 |
|---|---|---|
| real_front.png | 7de96aab7895 | 眼球贴合且虹膜可见，额头和面颊可见微结构，发根偏整齐 |
| real_34.png | d65f76475e85 | 耳廓和鼻梁连续，鬓角与顶部仍可辨发片 |
| real_female.png | bff905fe4721 | 长发贴合头部，局部发束呈带状，睫毛有颗粒感 |
| real_bust.png | a9856e8a101f | 领口与肩部未见明显穿插，上衣残影已消除 |
| real_full.png | 1f3c6f3b4ed4 | 鞋底落地，双臂自然下垂，手指较僵硬 |
| real_street.png | fdbadb7e71db | 第三人称背面可见波浪发束、衣裤和双鞋，长发不做动态碰撞 |

六幅图中未见明显的皮肤 UV 断裂、反法线、眼眶露空、整片毛发脱离或衣物大面积穿帮。尚不能认定达到摄影级画质，未逐一验收全部极端参数组合。胡须与部分表面微结构由 OMG 生成，虹膜原图的摄影来源未获证实。

## 性能采样

本机 2 GiB 级内存，llvmpipe LLVM 22.1.3、Vulkan 1.4.354。加载人形数据后用相位步长 0.19634954、步态权重 1，预热 4 次并采集 32 次 `Model::evaluate`。build/char-bench.log 记录加载 857 ms，默认参数 CPU 中位 11.34 ms、P95 12.96 ms，随机种子 1987 中位 14.11 ms、P95 15.93 ms。与图形验收并发运行，数据只用于量级判断，不含 GPU 和网格上传。创作界面固定姿态复用网格。软件设备上的读回时间不能推断独显帧率。

## 独立测试结论

test-engineer 在同一候选前后复算摘要，最终 7/7 通过，共 244.81 秒。build/char-qa-input.log 保存输入清单，build/char-qa.log 保存执行结果。runtime.walkable 71.31 秒，gltf_character 0.66 秒，xiangzhou.character 2.46 秒，xiangzhou.profile 0.06 秒，runtime.xiangzhou 166.20 秒，texture.contract 0.03 秒，runtime.texture_pbr 4.06 秒。步行四机位、香洲六机位和三项贴图夹具请求核心及同步验证，日志中无 Vulkan 验证错误或 VUID。驾驶回放速度 5.97，coffee、office、drive 均完成。

从校验过的原始压缩包向独立目录重复烘焙，`cmp` 逐字节相同。使用 `--character-asset` 载入成品副本时，与内置人物的正面 PNG 解码后像素完全相同。指定缺失文件和七字节错误文件均明确失败。用隔离的资产目录编译相同的 Model 源，验证自动选取 custom.glb、损坏时不回退、显式路径优先。对应日志为 build/char-repeat.log、build/char-overrides.log 和 build/char-select.log。未验证第三方任意骨架。独立测试与技术审查通过，摄影级主观验收仍保留在 Review。
