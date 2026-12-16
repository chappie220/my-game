# 推理计算量

## 行星地形和自然物

`--planet` 与 `--planet --play` 的地形及生态生成采用下表的五档积分预算。档位随世界定义传递给工作任务，并参与瓦片缓存键。世界存档标识保持不变。需要复现相同局部形态时应同时固定模型、种子、档位、LOD 和气候时间。

Very High 和 Ultra 的地形评分惩罚平均高程偏移和相邻位置的过大起伏，生态评分奖励活跃候选并扣除拥挤代价。所有档位共用同样的水面、接地、接缝和占地约束。高档会显著增加首次进入和气候刷新耗时。详见[模型与验收](DIFFUSION_WORLD.md)。

## Layout inference effort

`--ai-effort low|medium|high|very_high|ultra` applies to HillsideHouse,
HighRise, Shop, MixedUse and the walkable settlement (including its streaming
worker). It has no effect on the separate metro / study-xiangzhou planner.

| Tier | Integrator | Steps | Candidates | Velocity evaluations |
|---|---|---:|---:|---:|
| low | Euler | 4 | 1 | 4 |
| medium | Euler | 8 | 1 | 8 |
| high (default) | Euler | 12 | 1 | 12 |
| very_high | Heun | 16 | 2 | 64 |
| ultra | Heun | 24 | 4 | 192 |

The shipped tensors, profiles, PCG32 Gaussian initialization and FP math are
unchanged. High goes through the legacy sampler. Heun evaluates at both
ends of each interval, including time 1 on the final corrected update.
Both the predictor and the completed update respect the upstairs stair lock;
time 0 starts with noise. Candidate zero shares the base noise and further
candidates use deterministically mixed sub-seeds. Exact score ties keep the
earliest candidate. No timing or addresses feed the scoring.

Projection and scoring differ by programme. Stage A ranks projected room
plans and their door trees. Residential Stage B uses the actual furniture
projection, with penalties for repair, synthesized/missing items and intrusion
into room margins, and rewards alignment, functional groups and walk-grid
coverage. Commercial rooms and retail use the actual reserved placement bays
and alignments rather than comparing raw logits. The same safety projectors
are used for all tiers, and optional placements still obey the relevant
room class and storefront constraints. More compute is not a guarantee of a
higher score or of a perceptible visual gain across all scenes.

Integration and candidate tensors sit in the preallocated model Arena. Stage A
uses pre-reserved room/door scratch; broad Stage B projection reserves one
16 MiB bounded block per extended residential furnishing network (no heap
fallback during scoring). This is separate from the numerical tensor budget.
Scene/mesh allocation and loading weights from disk are outside inference.

Reproduce the paired benchmark with `omg_ai_effort_tests assets 32`.
It uses 32 matched seeds per tier for residential living/bedroom fixtures and
32 for retail café/store. The latency is the per-request sampler wall time,
including best-of-N candidate projection/scoring where applicable, excluding
asset loading, final scene assembly, traversals and renders. Displacement is
the sum of matched centres' raw-to-projected XY correction per layout, including
clamps/snaps as well as MTV moves. The residential and retail scores use
different scales; compare tiers within a group. The CSV reports actual OBB
and reachability assertions and a deterministic output checksum, excluding
timings. It doesn't represent a full-city frame-time measurement.

For matched Vulkan shots:

```sh
./build/release/omg_runtime --hillside-house --house-view layout-compare --seed 4 --ai-effort high --headless --validation --capture house.ppm
./build/release/omg_runtime --shop --type cafe --shop-view interior --seed 4 --ai-effort high --play --headless --validation --capture cafe.ppm
```

The house view is a fixed seed-4 quality-camera fixture, with an obstruction
check before capture. The café uses the normal input-driven tour to its
unchanged view. Use independent runs for each tier.
