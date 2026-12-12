---
name: terrain-surface
description: 将 OMG 的地形与水域数据转换为一致的网格、LOD、碰撞和表面查询，诊断混合 LOD 裂缝、法线、岸线和可走边界。
---

# 地表网格与可交互边界

## 使用场景和约束

适用于混合 LOD 裂缝、接地台阶、桥下净空、法线与岸线漂移。区分 [行星地表](../../../engine/terrain/surface.cpp)、[地表射线](../../../engine/terrain/collision.cpp)、[局部聚落铺装](../../../engine/settlement/pavement.cpp) 和 [都市圈地表](../../../game/runtime/metro_surface.cpp)。基础地貌见 [terrain-geology](../terrain-geology/SKILL.md)，上传激活见 [world-streaming](../world-streaming/SKILL.md)。

[Patch](../../../engine/planet/types.hpp) 在 Tile 外另带 stitch 掩码。固定 Tile 切换 stitch 并复验三角形和射线。都市圈沿共享边对照两侧剖分、河道加密与桥头横坡，分别检查桥面、河床及侧坡。用 [地表测试](../../../tests/metro_surface.cpp) 核对几何，再看真实斜视和近景。绘制变淡时先核对 [覆盖权重](../../../shaders/common/coverage.glsl)，避免通过改高程补显示缝。

## 工作流程和实现

1. 每边 R 个格子的区块使用 R+1 个顶点采样。边和角由全局整数采样地址确定，法线若依赖中心差分则加一层邻块 halo，按实际采样间距计算切向差。地形法线在局部基下插值时保持归一化，设计刻意断开的崖壁或两侧法线使用显式拓扑。
2. 固定网格三角剖分与游戏查询的插值规则。将允许的高度偏差、坡度和法线误差写入接口契约，让渲染与碰撞可核对同一位置。按采样、网格生成、上传、碰撞安装分阶段。固定每块的 R 时网格 O(R²) 时间和空间，跨块可并行求样，提交前验证同源数据版本。
3. 若相邻 LOD 相差一级，在共享边按 2:1 比率调整三角带，让细边可见顶点和粗边共用端点。为角点组合写验证夹具。单条接边调整 O(R)。对于更大 LOD 差，限制邻居等级差或补齐过渡。选固定碰撞精度或具有验证的过渡网格。裙边可用作显示兜底。
4. 从同一高程和水域接口派生岸距、材料坡度和进入或离开水域的阈值。设置显式迟滞，若表面视觉波浪只影响画面，触发和漂浮的权威水位留在模拟侧。修改地形后产生新版本，协调地形、碰撞和导航的激活边界。
5. 利用 [现有渲染链路](../../../docs/RENDERING.md) 的相机相对坐标和回读模式建立固定视角。新增按区块颜色、法线和碰撞偏差的诊断时在 renderer 层消费数据，GPU 实现细节留给 RHI。

## 质量检查和验收

比较水平及竖直接边上的采样、相邻切向基与误差上界。覆盖四块交角、负坐标、混合 LOD 特殊角、陡坡、低画质、重载和更新同一块时出现陈旧结果的情况。实际运行跨边走动与水陆双向穿越，记录钩子采样中的高度和触发次数并目视检查。报告块网格构造时间、几何内存和碰撞刷新延迟。

## 常见错误

仅加裙边后关闭碰撞测试。把最高地形采样分辨率等同于所有系统 LOD。在局部网格参数中用块编号决定共享边三角形方向。用渲染波峰直接切换游泳状态。

## 参考

[Open Game Skills 的地表契约及验收场景](https://github.com/jammyfu/open-game-skills/tree/cdd133e8fd71b45fb519c49cd3532b1bed3ec83c/skills/disciplines/terrain-surface)。[Cesium 多分辨率地形规格中的边索引说明](https://github.com/CesiumGS/quantized-mesh/blob/50f791a33672e17cb099b70fd73455bafdcfc3e6/README.md)。
