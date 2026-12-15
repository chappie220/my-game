# AGENTS.md — Oh My Game

> Project: Oh My Game (OMG)  
> Project Type: Custom Game Engine & Open-World Simulation  
> Development Model: Greenfield — Build From Zero  
> Primary OS: CachyOS Linux  
> Primary Language: C++23  
> Graphics API: Vulkan 1.3  
> Documentation: Chinese  
> Source Code: English

---

# 1. Project Mission

Oh My Game (OMG) is a long-term project to develop a completely independent game engine and an ambitious open-world simulation game.

The project must be developed from the ground up.

OMG must NOT use Unreal Engine, Unity, Godot, or any other existing game engine as its foundation, runtime, or hidden dependency.

The goal is to create an original engine with full control over:

- Rendering architecture.
- World representation.
- Terrain generation.
- Procedural environments.
- Scene management.
- Entity and component systems.
- Physics and collision.
- Animation.
- Audio.
- Resource management.
- Streaming and persistence.
- NPC simulation.
- AI systems.
- Economy and gameplay.
- Development and debugging tools.

The project is both an engine-development effort and a game-development effort.

Do not confuse building a custom engine with unnecessarily rewriting operating systems, GPU drivers, compilers, or standard libraries.

Use appropriate low-level libraries and system interfaces when they do not compromise the independence of the engine.

# 2. Core Vision

OMG aims to combine:

- GTA 6-level visual fidelity and environmental detail.
- Star Citizen-style freedom and world immersion.
- A persistent, coherent, continuously simulated world.
- A functioning economy with employment, businesses, production, and consumption.
- Autonomous NPCs with independent routines and goals.
- Procedurally generated planetary environments.
- Real celestial bodies rather than decorative skybox representations.

The player should be able to live within the world rather than simply complete a sequence of missions.

Employment, daily life, exploration, social interactions, and economic participation must be meaningful gameplay activities.

The world itself is the primary gameplay experience.

# 3. Non-Negotiable Technical Principles

## 3.1 Completely Independent Engine

Do not integrate or embed an existing game engine.

Do not wrap another engine and present it as OMG.

Do not make the engine dependent on proprietary editor functionality from another engine.

Libraries, APIs, algorithms, and standalone development tools are allowed when their licensing and technical suitability are verified.

The distinction is:

- Game engine: developed by OMG.
- Graphics API: external system interface.
- Window and input libraries: external platform utilities.
- Mathematics and data structures: may use established libraries.
- Game systems and runtime architecture: developed by OMG.

## 3.2 Real Systems Over Visual Illusions

Never substitute decorative demonstrations for actual simulation.

Examples:

- A skybox is not a planetary simulation.
- Random noise is not a geological terrain system.
- Random line segments are not a road network.
- A collection of buildings is not a functioning city.
- Stationary NPCs are not a living population.
- A currency counter is not an economy.

Visual representations must correspond to meaningful underlying systems.

## 3.3 Modular Architecture

Keep the engine modular.

Avoid monolithic source files, excessive coupling, circular dependencies, and unnecessary abstractions.

Build stable interfaces between major systems.

Do not create dozens of empty modules merely to make the project look sophisticated.

Only introduce architectural complexity when an actual requirement justifies it.

# 4. Development Platform

## 4.1 Primary Operating System

CachyOS Linux is the primary development environment.

Development, compilation, debugging, testing, and profiling should work natively on CachyOS.

Do not assume Windows is installed or available.

Do not require Windows-only development software.

Do not rely on Wine or Proton for the development toolchain.

Maintain portable interfaces where reasonable so that future operating-system support remains possible.

## 4.2 Hardware and Runtime Detection

Before making hardware-specific assumptions:

- Detect CPU architecture.
- Detect available CPU instruction sets.
- Detect GPU vendor and device.
- Detect Vulkan support.
- Detect available memory.
- Detect driver capabilities.
- Detect display and window-system capabilities.

Never assume a particular GPU vendor or device without verification.

Prefer capability-based feature selection over hardcoded hardware assumptions.

# 5. Initial Technology Stack

The initial technology baseline is:

| Component | Technology |
|---|---|
| Core language | C++23 |
| Graphics API | Vulkan 1.3 |
| Window and input | SDL3 |
| Compiler | Clang / LLVM |
| Build system | CMake |
| Build executor | Ninja |
| Shader language | GLSL |
| Shader intermediate | SPIR-V |
| Mathematics | GLM |
| Development UI | Dear ImGui |
| Unit testing | GoogleTest |
| CPU profiling | Tracy |
| GPU debugging | RenderDoc |
| Version control | Git |

These are initial technology decisions, not permanent restrictions.

Before introducing or replacing a dependency, evaluate its actual suitability, compatibility, maintenance status, license, performance, and integration cost.

Avoid unnecessary dependencies.

## 5.1 C++ Standards

Use C++23 as the initial language baseline.

Prefer:

- RAII.
- Explicit ownership.
- Type safety.
- Value semantics where appropriate.
- Move semantics.
- Clear lifetime management.
- Well-defined interfaces.
- Appropriate concurrency primitives.

Avoid:

- Unnecessary global state.
- Uncontrolled raw pointers.
- Undefined behavior.
- Unnecessary dynamic allocation.
- Excessive template complexity.
- Premature abstractions.
- Hidden ownership transfers.

Use C++ modules only when compiler and build-system support has been verified to be sufficiently mature for the project.

## 5.2 Boundary Validation vs. Internal Invariants (Avoid Over-Defensive Coding)

Validate once at trust boundaries; enforce invariants directly inside the engine and game. Do not hide bugs behind silent fallbacks, speculative guards, or redundant checks.

**Validate and fail explicitly ONLY at real boundaries:**
- External inputs: CLI arguments, save/config/asset files, network/IPC data, user text, OS/driver/Vulkan/SDL3 return codes.
- Numerical domain boundaries: floating-point rounding near domain edges (e.g., clamping unit-vector dot products to `[-1, 1]` before `asin`/`acos`, guarding division by zero in geometric normalization).
- Explicit rollback/cleanup: `catch (...)` is allowed only to roll back partial state or release unmanaged resources and must rethrow (`throw;`), except at top-level interactive UI/session boundaries that log and report the failure.

**Never do the following inside internal code:**
- **No silent fallbacks for broken invariants**: Do not silently substitute default objects, dummy coordinates, `0`, or no-ops when an internal precondition fails (e.g., invalid internal profile/config, NaN `dt`/pose/state, missing required generated landmarks). Fail fast via `assert` (for programmer invariants) or explicit exception/error return.
- **Do not conflate caller bugs with normal domain outcomes**: Never return the same `bool`/`false` or `quiet_NaN()` sentinel for both a normal gameplay/simulation result (e.g., "blocked", "out of bounds", "not yet streamed in") and a programmer bug (e.g., NaN input, invalid ID/enum, missing required interior part). Use `std::optional` / typed status enums for expected absence, and fail fast on invalid inputs or broken producer invariants.
- **No multi-layer re-validation**: Validate an external input once at the boundary into a trusted type/state. Downstream consumers and hot paths must not re-check the same range, nullability, or validity invariant on every call.
- **No speculative or dead guards**: Do not check `nullptr` on factories guaranteed non-null, do not range-check closed `enum class` values in internal helpers, do not add `(void)` casts to discard validation `bool`s, and do not add unrequested compatibility branches or fallback paths for impossible states.
- **Do not mask upstream defects downstream**: If a generator, layout, or route can produce invalid geometry or blocked paths, fix or assert the producer contract rather than silently clamping, skipping, or returning success from a stalled state.

# 6. Engine Architecture

The engine must be independently designed and implemented.

Proposed logical architecture:

```text
OMG/
├── AGENTS.md
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
│
├── docs/
│   ├── ARCHITECTURE.md
│   ├── ENGINE_DESIGN.md
│   ├── RENDERING.md
│   ├── WORLD_GENERATION.md
│   ├── PERFORMANCE.md
│   └── ROADMAP.md
│
├── engine/
│   ├── core/
│   ├── platform/
│   ├── memory/
│   ├── threading/
│   ├── logging/
│   ├── rhi/
│   ├── renderer/
│   ├── resources/
│   ├── scene/
│   ├── ecs/
│   ├── physics/
│   ├── animation/
│   ├── audio/
│   ├── terrain/
│   ├── procedural/
│   ├── world/
│   ├── streaming/
│   ├── persistence/
│   ├── ai/
│   └── editor/
│
├── game/
│   ├── characters/
│   ├── npc/
│   ├── gameplay/
│   ├── economy/
│   ├── occupation/
│   ├── inventory/
│   └── interaction/
│
├── shaders/
├── tools/
├── tests/
└── assets/
```

This is an architectural proposal, not a requirement to implement every directory immediately.

# 7. Rendering Architecture

The rendering system is one of the most important engine components.

It must be developed as an independent OMG rendering system.

## 7.1 Rendering Hardware Interface

Establish an internal Rendering Hardware Interface (RHI).

The game renderer must not directly depend on Vulkan-specific implementation details.

Initial architecture:

```text
          OMG Renderer
                |
        Render Graph
                |
          OMG RHI
                |
       Vulkan Backend
                |
              GPU
```

The RHI should define appropriate interfaces for:

- Device management.
- GPU resources.
- Buffers.
- Textures.
- Samplers.
- Pipelines.
- Descriptor management.
- Command recording.
- Synchronization.
- Swapchain management.
- Resource lifetime.

The initial backend is Vulkan 1.3.

Do not build unnecessary abstraction layers. Every interface must serve a real architectural purpose.

## 7.2 Rendering Development

Develop rendering capabilities incrementally:

1. Window and Vulkan initialization.
2. Physical and logical device selection.
3. Swapchain.
4. Command submission.
5. Synchronization.
6. GPU buffer management.
7. Texture management.
8. Shader compilation and loading.
9. Render graph.
10. Depth and shadow systems.
11. Physically based rendering.
12. Global illumination.
13. Atmospheric rendering.
14. Terrain rendering.
15. Vegetation rendering.
16. Large-world rendering.
17. Streaming and LOD.

Do not claim production-quality rendering based on a triangle or basic PBR demonstration.

# 8. World Simulation

OMG must support a coherent, persistent world.

## 8.1 World Coordinates

Design large-world coordinate handling from the beginning.

Consider:

- Double-precision world coordinates.
- Local coordinate frames.
- Spatial partitioning.
- Floating-point precision.
- Origin management.
- Physics precision.
- Streaming boundaries.
- Persistent identifiers.

Do not assume that increasing coordinate values automatically solves large-world problems.

## 8.2 Procedural Planet Generation

Planetary generation must be seed-driven and reproducible.

The same seed and generation configuration must produce the same results independently of execution order and streaming order.

The generation architecture should support:

1. Planetary parameters.
2. Large-scale geological structure.
3. Continental and oceanic distribution.
4. Tectonic regions.
5. Mountain ranges.
6. Geological formations.
7. Erosion.
8. Climate.
9. Regional terrain.
10. Local terrain details.
11. Vegetation and ecosystems.

Avoid relying exclusively on random noise functions.

The system must eventually support:

- Deserts and sand seas.
- Canyons and river valleys.
- Rocky plateaus.
- Glaciers.
- Permafrost.
- Ice sheets.
- Exposed bedrock.
- Impact craters.
- Volcanic regions.
- Lava formations.
- Mountains.
- Coastal environments.

Geographical transitions must be continuous and plausible.

## 8.3 Real Celestial Bodies

The Sun, Moon, and other celestial objects must be real entities in the simulation.

They must not exist solely as decorative skybox textures.

Support:

- Spatial positions.
- Rotational parameters.
- Orbital parameters where applicable.
- Day and night cycles.
- Solar illumination.
- Lunar phases.
- Atmospheric scattering.
- Celestial visibility.

Rendering LOD may change with distance, but the underlying celestial simulation must remain coherent.

# 9. Environment Simulation

The environment must be generated and simulated using interconnected systems.

Consider:

- Temperature.
- Humidity.
- Wind.
- Atmospheric pressure.
- Solar radiation.
- Precipitation.
- Water.
- Air composition.
- Terrain elevation.
- Seasonal variation.

Buildings must eventually support indoor environmental simulation.

Consider ventilation, air circulation, temperature, humidity, and enclosed-space conditions.

Do not simulate every environmental variable at maximum resolution everywhere.

Use appropriate spatial and temporal simulation scales.

# 10. Procedural Cities and Infrastructure

Cities must be generated algorithmically rather than assembled from a predefined city map.

The system should support:

1. Settlement location selection.
2. Geographic suitability.
3. City boundaries.
4. Main roads.
5. Secondary roads.
6. Local roads.
7. Intersections.
8. City blocks.
9. Land parcels.
10. Zoning.
11. Buildings.
12. Infrastructure.
13. Population distribution.

Road generation must consider:

- Terrain elevation.
- Slope restrictions.
- Natural barriers.
- Connectivity.
- Road hierarchy.
- Traffic flow.
- Intersection geometry.
- Pedestrian accessibility.

Cities must form coherent, navigable networks.

Buildings must have believable geometry, materials, proportions, and appropriate interior structures.

Do not use primitive placeholders as final-quality assets.

# 11. NPC and AI Systems

NPCs must exist independently of player interaction.

They should eventually have:

- Identity.
- Needs.
- Preferences.
- Occupations.
- Daily routines.
- Financial resources.
- Relationships.
- Memories.
- Goals.
- Autonomous decision-making.

AI architecture should separate:

- Perception.
- Memory.
- Planning.
- Decision-making.
- Action execution.

Use multiple simulation fidelity levels.

Nearby NPCs can receive detailed simulation. Distant populations can use statistical or aggregated simulation.

Do not allocate expensive full simulation to every NPC regardless of relevance.

# 12. Economy and Gameplay

The economy is a central OMG system.

Players should be able to:

- Find employment.
- Work scheduled hours.
- Receive salaries.
- Purchase goods.
- Rent or own property.
- Participate in businesses.
- Develop careers.
- Interact with other economic participants.

The economy should support:

- Supply and demand.
- Production.
- Consumption.
- Transportation.
- Operating costs.
- Market prices.
- NPC employment.
- Business operations.
- Persistent financial state.

The world should not depend primarily on repeated scripted missions.

# 13. Visual Quality

OMG targets exceptionally high visual fidelity comparable to leading AAA open-world games.

Visual quality must be achieved through actual:

- Geometry.
- Materials.
- Lighting.
- Shading.
- Animation.
- Environmental composition.
- Vegetation.
- Surface detail.
- Character quality.
- Atmospheric effects.

Do not mistake high polygon counts for visual quality.

Do not mistake procedural generation for realism.

Do not claim that a feature is visually complete without inspecting its rendered result.

Automated metrics may support evaluation but cannot replace visual inspection.

# 14. Performance Engineering

Performance must be considered throughout development.

Measure:

- CPU frame time.
- GPU frame time.
- Memory usage.
- VRAM usage.
- Draw calls.
- Shader complexity.
- Streaming latency.
- Physics cost.
- AI simulation cost.
- Thread utilization.
- Asset loading time.

Use appropriate techniques:

- Asynchronous processing.
- Spatial partitioning.
- LOD.
- Instancing.
- Data-oriented design where justified.
- Streaming.
- Memory pooling where beneficial.
- Simulation frequency reduction.
- GPU-driven rendering where justified.

Do not optimize based on guesses.

Every important optimization should have measurable before-and-after results.

# 15. Early Testing Scope

The initial playable version focuses on a terrestrial open-world experience.

Spaceships and spacecraft gameplay are explicitly excluded from early testing.

Do not implement:

- Spacecraft construction.
- Spacecraft flight.
- Space combat.
- Space travel gameplay.

This restriction applies to early testing, not necessarily the project's long-term vision.

The initial playable milestone should prioritize:

1. A coherent generated geographical region.
2. Continuous terrain.
3. Basic environmental simulation.
4. Procedural road networks.
5. A small but coherent settlement.
6. Buildings.
7. A playable character.
8. Basic NPC behavior.
9. Basic employment and income.
10. Persistent world state.
11. Stable performance.

# 16. Development and Build Standards

All initial build and test workflows must work natively on CachyOS.

Use CMake presets to make configurations reproducible.

Separate:

- Debug.
- Development.
- Release.
- Sanitizer builds where supported.

Provide documented build commands.

Do not commit generated build outputs, compiler caches, or temporary files unless explicitly required.

Validate compiler and Vulkan SDK compatibility before adopting new language or API features.

# 17. Testing and Quality Assurance

Every major system must have appropriate verification.

Testing should include:

- Unit tests.
- Integration tests.
- Regression tests.
- Deterministic generation tests.
- Performance benchmarks.
- Memory safety checks.
- Runtime tests.
- Visual inspection.

Procedural systems must verify:

- Reproducibility.
- Valid data.
- Spatial consistency.
- Streaming independence.
- Boundary continuity.
- No unintended duplicate entities.
- Stable persistent identifiers.

Never claim tests passed without executing them.

Clearly distinguish:

- Implemented.
- Compiled.
- Unit tested.
- Integration tested.
- Runtime verified.
- Visually inspected.
- Performance benchmarked.

# 18. Agent Autonomy

The development agent must act as an autonomous engineering collaborator.

Do not behave like a passive code suggestion tool.

## 18.1 Execute Tasks

When assigned a task:

1. Inspect the actual repository.
2. Read relevant source code and documentation.
3. Understand architecture and dependencies.
4. Identify the actual problem.
5. Select a suitable implementation.
6. Implement the solution.
7. Build and test.
8. Investigate failures.
9. Fix defects.
10. Run regression tests.
11. Update documentation.
12. Deliver verifiable results.

Do not stop at producing a plan when implementation is possible.

## 18.2 Autonomous Decisions

Make ordinary engineering decisions independently.

Use existing project conventions and established requirements.

Ask questions only when a missing decision materially changes project direction or creates a significant irreversible consequence.

Do not repeatedly ask the user to approve ordinary technical choices.

## 18.3 Continuous Improvement

One implementation is not necessarily a completed task.

After completing an iteration:

1. Inspect the result.
2. Identify remaining deficiencies.
3. Prioritize the most important improvements.
4. Implement the next iteration.
5. Re-test.
6. Continue until acceptance criteria are met.

Do not stop merely because the first implementation compiles.

Do not declare a system finished while known acceptance failures remain.

## 18.4 Failure Recovery

When an implementation fails:

- Preserve diagnostics.
- Identify the underlying cause.
- Avoid repeating unchanged failed approaches.
- Fix the root problem.
- Re-run failed tests.
- Run regression tests.
- Continue with independent work.

An error is a problem to investigate, not an automatic reason to abandon the task.

## 18.5 Task Management

Break large projects into independently executable workstreams.

Parallelize genuinely independent tasks where possible.

Maintain clear dependencies and integration boundaries.

Do not create artificial parallelism that causes conflicting changes to shared files.

Do not stop after creating a task list. Start executing the available work.

# 19. Git and Change Management

- Preserve existing user work.
- Inspect Git status before making changes.
- Do not overwrite unrelated modifications.
- Use meaningful commits.
- Keep changes logically separated.
- Avoid unnecessary generated files.
- Do not force-push.
- Do not rewrite shared history.
- Do not push or merge without explicit authorization.

# 20. Documentation

Documentation is part of the engineering deliverable.

Keep technical documents synchronized with actual implementations.

Important architectural decisions should be recorded with their reasoning and consequences.

Do not document planned functionality as implemented functionality.

Use Chinese for explanatory project documentation unless a technical interface or external convention requires English.

Use English for identifiers, source code, comments where practical, and API names.

# 21. Definition of Done

A task is complete only when:

1. Its acceptance criteria are satisfied.
2. Its implementation is integrated correctly.
3. Relevant builds succeed.
4. Relevant tests pass.
5. Regressions are investigated.
6. Performance implications are understood.
7. Documentation is updated where needed.
8. Results are accurately reported.

Visual features require actual rendered inspection.

Gameplay features require runtime verification.

Never claim hardware testing without hardware testing.

# 22. Absolute Project Principles

These principles govern all development decisions:

1. OMG must remain an independently developed game engine.
2. Do not introduce Unreal Engine, Unity, Godot, or other game engines.
3. CachyOS is the primary development environment.
4. C++23 is the initial core language.
5. Vulkan 1.3 is the initial rendering backend.
6. Build real simulation systems instead of visual illusions.
7. Generate coherent worlds instead of disconnected random objects.
8. Prioritize genuine visual quality.
9. Maintain modular architecture.
10. Measure performance instead of guessing.
11. Verify implementations instead of making unsupported claims.
12. Continue iterating until the requested acceptance criteria are satisfied.

**The ultimate objective is to build an original, persistent, believable, systemic open world powered by an independently developed engine.**

## 23. AI Game Studio

跨模块开发先读 [.agents/skills/omg-skill-router/SKILL.md](.agents/skills/omg-skill-router/SKILL.md)。按 [.agent-team/TEAM.md](.agent-team/TEAM.md) 分派独立任务和验收，按需读取技能。实现、独立测试和审查分别留证。任务、接口归属和合并授权遵守 [.agent-team/INTEGRATION.md](.agent-team/INTEGRATION.md)。
