# 星球宏观 AI：Batch 2

原有启动命令保持旧星球不变。使用 `--planet-ai on` 启用，未选档位时为 `high`；在无存档的星球浏览或全局聚落模式下，单独指定 `--ai-effort` 也会启用宏观场。为兼容已有世界，使用 `--planet --play`、`--world-state` 或 `--world-save` 时，单独指定档位保持原有地形和布局推理语义。要在这些模式启用宏观场，创建和重开世界时都要加 `--planet-ai on` 并使用相同档位。工业城采用固定测区，不支持启用宏观场。用 `--planet-ai off` 显式关闭。

```sh
./build/release/omg_runtime --planet --planet-ai on --ai-effort high
./build/release/omg_runtime --settlement global --planet-ai on --world-layer 7
./build/release/omg_runtime --planet --planet-ai on --headless --region-level 3 \
  --route land-coast --frames 1 --validation --capture build/coast.ppm
./build/release/omg_civilization atlas build/ai-atlas --seed 74821 --region-level 4 \
  --planet-ai on --ai-effort high --save build/ai.civ
./build/release/omg_civilization atlas build/ai-atlas-replay --replay build/ai.civ
```

在宏观 AI 世界中，将地图视角朝向可用的沿海小聚落后按回车，可以沿飞行路径落到步行高度；有风险的选址和大城市仍使用原有鸟瞰。自动回放调用同一个回车选点处理逻辑，不是实体键盘测试。

图层 7 把通过物理初筛的宏观选址先验、聚落、农田与实际道路拓扑同时显示出来。色点是候选先验，不代表已经有道路或城市；道路折线来自已完成的通行图。地面回放从整球视角起飞，经过原有 Flight 路径后等待地形与局部街区发布，最后验收干地碰撞支撑，不把固定镜头当成实际落地。

| 档位 | 每面网格间隔 | 全局候选 |
| --- | ---: | ---: |
| low | 8 | 1 |
| medium | 12 | 1 |
| high | 16 | 1 |
| very_high | 24 | 2 |
| ultra | 32 | 4 |

每颗行星只建立一次不可变的立方球宏观场；以世界单位方向查询，跨相邻面共享边界采样。真实地形、法线、碰撞和区域勘测使用同一高度结果，不在地形顶点或相机查询时重复推理。候选采用独立整型混种，使用固定容量的存储完成模型前向、候选打分与选优；仅在外部发布时分配一次共享场。陆海、冰、坡度、生态保护与洪水否决仍优先，模型只给可用地点增加排名信息。

模型为 8→16→3 的 MLP，训练标签来自有地貌、湿度和交通规则的合成教师，不是实测地球。离线脚本 `tools/train_planet_macro.py` 使用 NumPy；运行时和模型验证不引入 NumPy、ONNX、Eigen 或 PyTorch。训练 10,000 条，留出 2,288 条；FP32/FP16 都有独立 Golden 包。引擎使用经核验的嵌入 FP32 数据，外部二进制供留档与数值核对。

角色飞行存档和聚落配方均绑定宏观档位、模型指纹和算法版本。关闭 AI 的既有标识与配方保持字节兼容；重放时显式冲突的 CLI 档位会被拒绝。宏观分数是本网格的内部选优指标，不承诺每颗星球升档后现实道路连通率单调上升。基准中道路连通率是**最大实际道路连通分量的中心数 / 全部中心数**，不把隔海未建道路的聚落强行算为连通。
