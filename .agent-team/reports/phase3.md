# Phase 3 独立渲染验收

2026-12-12，主工作区 main，初始干净基线 ebd6402。修改前重新构建 Debug，6 项 CTest 通过。真实启动链包含 Application、TaskSystem、ResourceManager、Scene、ECS、Transform、Camera 与 Vulkan。初始场景的合并网格和手工屏障已替换。没有合并或推送分支。

## 候选与归属

- studio-cto 集成并负责 Vulkan、资源、同步和测量接口。engine-architect 在 codex/p3-graph 负责图与测试。rendering-engineer 在 codex/p3-world 负责运行时场景和可见性。shader-material-artist 在 codex/p3-shader 负责 GLSL、编译、反射和变体。performance-engineer 提供采样与初测，集成者重跑最终版。
- 最终源码 SHA-256 为 `4e8c6ced1c0cf38f8cfcc710be0cf1adc7aac7f07ff9b1daa40d406fd532134f`。将以下命令在仓库根目录用 Bash 执行。范围不含文档、账本与生成物。

```bash
git ls-files --cached --others --exclude-standard -z -- CMakeLists.txt engine game shaders tests tools |
  sort -z | while IFS= read -r -d '' file; do
    if test -f "$file"; then sha256sum "$file"; fi
  done | sha256sum
```

## 构建、独立测试与复核

初版 117207a2 的图形测试通过后，test-engineer 和 independent-code-reviewer 发现同时回读与采样会重复首行 GPU 时间。审查另发现正交高光使用透视视线。最终版回读只等围栏，正交视线取投影深度行的反方向，绘制失败的设备拒绝重试，dev 也可热重载，附件分配使用编译槽位。

- test-engineer 在隔离的 build/p3/qa 配置 Clang Debug 和 OMG_GRAPHICS_TESTS，初版干净构建，最终版重编。最终 CTest 14/14，11.31 s。核心和同步验证均无报错。X11 重建到 720×480、最小化恢复及退出通过。复查 captures、ctest.log、Testing/Temporary/LastTest.log、extra.log、fault.log。
- 两次各 600 帧每帧替换网格。首帧 12211832 B，此后每帧 12203640 B。16 局域灯负载下热重载两次，nvidia-smi pmon 五次读数均 26 MB。30 帧切换图后，独立注入 3 个索引绘制 6 个，先拒绝越界，再拒绝失败设备重试，析构无验证错误。采样稳定只覆盖这段运行。
- independent-code-reviewer 对最终摘要复核，图、资源寿命、同步、正交视线、时间戳和异常路径通过，未发现阻塞问题。未以代码审查替代运行测试。
- 集成者复跑 Debug 14/14、dev、Release、ASan+UBSan CPU 各 12/12。最终 llvmpipe 单独运行 graphics.py 和窗口测试。桌面 LeakSanitizer 的历史外部分配问题仍单列。性能表和工具见 [实测](../../docs/PERFORMANCE.md)。

## 回读与限制

GTX 1050 Ti，NVIDIA 580.196.07，960×640，默认 [场景参数](../../docs/MATERIAL_SYSTEM.md)。着色器 manifest.json SHA-256 为 `ab9c3efb20ab54e36c94f5022615fd7096c5220bc1e28bc71486f699d1dfb6d2`。每个镜头保存 8 位 RGB 回读与 JSON。下列差异为任一通道绝对变化大于 5 的像素数。

| 机位或对照 | 观察 |
|---|---|
| [默认](../../docs/images/phase3.png) 与关闭阴影 | 21401 像素变化，阴影局限于遮挡区域，未见大面积条纹或显著阴影脱离 |
| [正交边界](../../docs/images/phase3-edge.png) 与关闭阴影 | 13346 像素变化，投影者在左侧画外。中间近球遮挡远球，右侧球保留部分覆盖 |
| 相机平移、正交投影 | 分别变化 203279、439662 像素，人工复核投影与构图 |
| 材质更新、关闭局域灯 | 分别变化 107795、146173 像素，球体红色自发光与局域光变化可见 |
| 整体十亿米级偏移 | 超过阈值的变化为 0，非逐位相同保证 |

单帧在途、单方向光投影、固定共享纹理、解析环境光和直接绘制是当前边界。画面用于验证，未测级联过渡、行星地形或量产资产。GPU 驱动路径仅完成能力探测与设计。
