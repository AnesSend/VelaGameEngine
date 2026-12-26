# AGENTS.md

Guidance for any agent working in the Vela repository. Read this before changing code.

## What Vela is

Vela is a production-grade 3D game engine for Windows, macOS and Linux (Ubuntu 24+).

- C++20, CMake 3.24+, Vulkan (through NVRHI), GLFW, glm, miniaudio, Lua (planned), Jolt (planned).
- One static library (`Vela`) plus three executables: `VelaEditor`, `VelaPlayer` (runtime) and `VelaCli`.
- The editor must be fully drivable by an agent: every authoring operation exists as a CLI/scriptable
  command, not only as a UI action.

## Layout

| Path | Contents |
| --- | --- |
| `Engine/src/Vela/Core` | Logging, filesystem/VFS, UUID, time, JSON, half-float conversion |
| `Engine/src/Vela/Math` | glm typedefs (`Vector3`, `Matrix4`, ...) and helpers |
| `Engine/src/Vela/Asset` | `AssetManager`, `Texture2D`, `Model`/`Mesh`/`Material`, glTF importer |
| `Engine/src/Vela/Scene` | ECS `Scene`, `Entity`, components, prefabs, scene (de)serialisation |
| `Engine/src/Vela/Renderer` | `VulkanContext`, `Renderer`, `IBLBuilder`, `ShaderLibrary`, `Camera` |
| `Assets/Shaders` | GLSL 460 sources, compiled to SPIR-V by `cmake/VelaShaders.cmake` |
| `Tests/src` | Unit tests (`VelaTests`), one file per subsystem |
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
graphical session. See `.agents/skills/vela-cli/SKILL.md` for the command reference.

- Commands are line oriented: `verb noun [key=value ...]`, quotes group tokens with spaces.
- Data commands answer with JSON; state changing commands answer with a short message.
- A command must never crash on bad input. Missing entities, unknown component types, unparsable
  numbers and absent components all return an error string and leave the scene untouched.
- New components need a branch in `AddComponentByName`, `HasComponentByName` and `ApplyProperties`,
  plus coverage in `Tests/src/CliTests.cpp`.

## Testing rules

- Every subsystem has a unit test file; new engine code needs tests in the same commit.
- `Renderer.RendersSceneWithGeometryAndLighting` renders a scene that exercises glTF meshes,
  materials, textures, directional/point lights, shadows, SSAO, bloom, tonemapping and the HDRI IBL
  path. It asserts on real pixels (sky is blue, geometry is lit, ground is not black), not just on
  "the file exists". Keep it that way: a black frame must fail.
- Rendered images are written to `build/bin/TestOutput/*.png` for inspection.

## Workflow

- Do not look outside the repository for reference implementations.
- Keep changes focused; no drive-by refactors in the same commit as a fix.
- Before committing: build clean (warnings are errors), run `./VelaTests`, and review the diff against
  the style rules above.
