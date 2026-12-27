# AGENTS.md

Guidance for any agent working in the Vela repository. Read this before changing code.

## What Vela is

Vela is a production-grade 3D game engine for Windows, macOS and Linux (Ubuntu 24+).

- C++20, CMake 3.24+, Vulkan (through NVRHI), GLFW, glm, miniaudio, Lua 5.4, Jolt Physics.
- One static library (`Vela`) plus three executables: `VelaEditor`, `VelaPlayer` (runtime) and `VelaCli`.
- The editor must be fully drivable by an agent: every authoring operation exists as a CLI/scriptable
  command, not only as a UI action.

## Layout

| Path | Contents |
| --- | --- |
| `Engine/src/Vela/Core` | Logging, filesystem/VFS, UUID, time, JSON, half-float conversion |
| `Engine/src/Vela/Math` | glm typedefs (`Vector3`, `Matrix4`, ...) and helpers |
| `Engine/src/Vela/Asset` | `AssetManager`, `Texture2D`, `Model`/`Mesh`/`Material`, glTF importer |
| `Engine/src/Vela/Scene` | ECS `Scene`, `Entity`, components, `ComponentProperties` metadata, prefabs, scene (de)serialisation |
| `Engine/src/Vela/Physics` | `PhysicsWorld`: Jolt world mirroring the scene, raycasts, fixed stepping |
| `Engine/src/Vela/Scripting` | `ScriptEngine`: Lua 5.4 host, entity bindings, script lifecycle |
| `Engine/src/Vela/Game` | `PlaySession`: owns physics and scripting, runs fixed-step frames |
| `Engine/src/Vela/Renderer` | `VulkanContext`, `Renderer`, `IBLBuilder`, `ShaderLibrary`, `Camera` |
| `Assets/Shaders` | GLSL 460 sources, compiled to SPIR-V by `cmake/VelaShaders.cmake` |
| `Tests/src` | Unit tests (`VelaTests`), one file per subsystem |
| `Assets/Scenes/EngineShowcase.velascene` | Acceptance scene using every component and scripting feature |
| `Assets/Scripts` | Behaviour scripts written against the Lua API |
| `Engine/src/Vela/Cli` | `CommandProcessor`: the line oriented authoring API |
| `Editor`, `Runtime`, `VelaCli` | Application entry points |

## Build and test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j 16
cd build/bin && ./VelaTests            # whole suite
cd build/bin && ./VelaTests --filter Renderer --verbose
```

- The suite runs headless on lavapipe; no GPU or display is required.
- Shaders rebuild as part of the build (`vela_add_shader_target`); a shader edit only needs `cmake --build build`.
- Tests must pass before anything is committed. Do not commit with a red suite.

## Code style (Hazel)

Follow [Hazel](https://docs.hazelengine.com/HazelForEngineers/DeveloperGuide#naming):

- Types, functions, methods, enums: `PascalCase`. Namespaces: `PascalCase` (`Vela`).
- Local variables, parameters, struct members: `PascalCase`.
- Class data members: `m_PascalCase`. Static members: `s_PascalCase`.
- Macros and constants: `SCREAMING_SNAKE_CASE`, engine macros prefixed `VELA_`.
- One type per file, file named after the type (`Renderer.cpp` / `Renderer.h`). `#pragma once`.
- `Ref<T>` for shared ownership, `Scope<T>` for unique ownership.
- 4 spaces, no tabs, braces on their own line, `nullptr` over `NULL`, no `using namespace` in headers.
- Comments explain *why*; never narrate the diff or restate the code.

## Renderer invariants (learned the hard way)

- **Push constants must be declared in the binding layout that the pipeline uses.** A pipeline layout
  only exposes a push-constant range if one of its binding layouts contains a
  `BindingLayoutItem::PushConstants`. `FrameLayout` carries `ObjectConstants`, `PrepassLayout` carries
  the same block, and the post layouts carry `PostConstants`. A missing declaration silently feeds
  zeros to the shader (a zero model matrix collapses geometry to a point).
- **Sample with explicit LODs in deferred/IBL code.** `texture()` computes the LOD from screen-space
  derivatives; on flat surfaces (constant normal) the derivative is zero and lavapipe resolves
  `log2(0)` to NaN, which then spreads through bloom into a black frame. Use `textureLod(..., 0.0)`
  for irradiance, BRDF LUT, shadow maps, SSAO and the skybox; prefiltered specular uses
  `roughness * 4.0`.
- **Pass order** (`Renderer::RenderScene`): shadow maps -> depth/normal prepass -> SSAO -> sky ->
  opaque (depth `LessOrEqual`, no depth write) -> transparent -> bloom -> tonemap -> composite.
  The prepass owns depth writes; the opaque pass relies on it.
- Every render target is `RGBA16_FLOAT` until the tonemap writes `RGBA8_UNORM`.
- Vulkan clip space is Y-down with NDC z in `[0, 1]`; the viewport flip is handled in the renderer,
  so shaders use the usual GL-style `gl_Position` and `v_TexCoord.y` reads top-down.

## Authoring through the CLI

`VelaCli` drives `Vela::Cli::CommandProcessor`, the same command surface the editor uses. Every
authoring operation must be reachable from it, because that is how an agent builds a game without a
graphical session. See `.agents/skills/vela-cli/SKILL.md` for the command reference and
`.agents/skills/vela-scripting/SKILL.md` for the Lua API.

- Component names and property keys behind `component add|set|list` come from one place:
  `Vela/Scene/ComponentProperties`. The CLI, the Lua bindings and the future editor all call it.
  Adding a component or property means editing that file and nothing else.

- Commands are line oriented: `verb noun [key=value ...]`, quotes group tokens with spaces.
- Data commands answer with JSON; state changing commands answer with a short message.
- A command must never crash on bad input. Missing entities, unknown component types, unparsable
  numbers and absent components all return an error string and leave the scene untouched.
- `component add` is idempotent: adding a component that already exists is a no-op so authoring
  scripts stay re-runnable.
- `physics`, `script` and `simulate` enter play mode (scripts run, physics steps). `scene new` and
  `scene open` leave it, so each scene gets a fresh session.

## Simulation invariants (learned the hard way)

- **Deferred destruction everywhere.** `Scene::RequestDestroy` only marks an entity; `FlushPendingDestruction`
  reclaims it. `ScriptEngine::Update` and `PlaySession` flush every tick, so a script can hold a handle
  across the frame and `Entity::IsValid` stays truthful.
- **Entity identity is a UUID.** Lua entity userdata stores the UUID and resolves through the scene on
  every call, so a destroyed entity raises a Lua error instead of touching freed memory. Handles are
  created per call, which is why the metatable implements `__eq`.
- **Script instance tables inherit through `__index`.** The per-entity table's metatable is
  `{ __index = ScriptTable }`; assigning the script table itself as metatable would lose every method
  because a table's fields are not automatically its `__index`.
- **A script that fails to load is still tracked.** Failed instances are kept (with `Failed = true`) so
  `script list` reports them and the engine does not retry the file every frame.
- **Jolt needs an allocator before anything else.** `PhysicsWorld::Impl` registers the default allocator
  in its constructor and unregisters it in its destructor; constructing `TempAllocatorImpl` first
  segfaults.
- **Fixed step ordering.** `PlaySession` calls scripts before physics each tick, so `SetVelocity` and
  `ApplyImpulse` from `OnUpdate` take effect in the same tick.

## Rendering invariants (frames in flight)

Volatile constant buffers hand out one version per command list. The renderer keeps three frames in
flight with `nvrhi` event queries (`Renderer::Data::FrameQueries`); without them the buffer versions
are never released and NVRHI logs *"maxVersions ... is insufficient"* every frame. If you add another
pass that writes `FrameConstants`, raise `maxVersions` or add a slot, never remove the throttle.

## Testing rules

- Every subsystem has a unit test file; new engine code needs tests in the same commit.
- `Renderer.RendersSceneWithGeometryAndLighting` renders a scene that exercises glTF meshes,
  materials, textures, directional/point lights, shadows, SSAO, bloom, tonemapping and the HDRI IBL
  path. It asserts on real pixels (sky is blue, geometry is lit, ground is not black), not just on
  "the file exists". Keep it that way: a black frame must fail.
- `Gameplay.ShowcaseScene*` loads `Assets/Scenes/EngineShowcase.velascene`, asserts every component
  type is present, runs the scene through `PlaySession` and checks real outcomes (entities rotate,
  bodies settle, prefabs spawn and expire, no script reports a failure). Extend the showcase scene
  whenever a component or scripting hook is added; the scene is the acceptance test.
- `Scripting.*` covers the Lua API: lifecycle hooks, entity and component access, prefab spawning,
  destruction, error reporting and physics bindings. Failed chunks are surfaced with their Lua error
  message through `RunOrFail`, so a red test names the offending line.
- Rendered images are written to `build/bin/TestOutput/*.png` for inspection.

## Workflow

- Do not look outside the repository for reference implementations.
- Keep changes focused; no drive-by refactors in the same commit as a fix.
- Before committing: build clean (warnings are errors), run `./VelaTests`, and review the diff against
  the style rules above.
