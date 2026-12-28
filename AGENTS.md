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
| `Engine/src/Vela/Editor` | `EditorState` (command-backed editor model, undo, selection, play mode) and `EditorCamera` (orbit camera) |
| `Engine/src/Vela/ImGui` | `ImGuiRenderer`: the NVRHI/Dear ImGui backend (atlas upload, pipeline, draw list replay) |
| `Assets/Shaders` | GLSL 460 sources, compiled to SPIR-V by `cmake/VelaShaders.cmake` |
| `Tests/src` | Unit tests (`VelaTests`), one file per subsystem |
| `Assets/Scenes/EngineShowcase.velascene` | Acceptance scene using every component and scripting feature |
| `Assets/Scripts` | Behaviour scripts written against the Lua API |
| `Engine/src/Vela/Cli` | `CommandProcessor`: the line oriented authoring API |
| `Editor/src/Editor` | `EditorApp` (window, panels, input, screenshots) in `vela_editor`, plus `Main.cpp` |
| `Runtime`, `VelaCli` | Application entry points |

## Build and test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j 16
cd build/bin && ./VelaTests            # whole suite
cd build/bin && ./VelaTests --filter Renderer --verbose
```

Package the showcase and run the result, which is how a shipping build is verified:

```bash
cd build/bin
./VelaCli --scene Scenes/EngineShowcase.velascene --command "export output=/tmp/Showcase"
cd /tmp/Showcase && ./EngineShowcase --headless --frames 60 --screenshot shot.png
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
- Never name an engine function after a Win32 macro (`CopyFile`, `DeleteFile`, `MoveFile`,
  `CreateDirectory`, `DrawText`, `LoadImage`, `min`/`max`). `<Windows.h>` turns those into macros, so
  the definition silently gets a different name and only the Windows link fails:
  `FileSystem::CopyFileTo` exists for exactly this reason.

## Graphics backends

The renderer is split into a facade and one backend per graphics API:

- `Renderer` (`Engine/src/Vela/Renderer/Renderer.{h,cpp}`) owns the window and the selected
  backend. It is the only type the editor, the runtime, the CLI and the tests use.
- `RendererBackend` (`RendererBackend.h`) is the API: frame lifecycle, scene rendering, offscreen
  readback, Dear ImGui. `VulkanRenderer` and `OpenGLRenderer` implement it.
- `GraphicsTypes.h` holds the API-agnostic types: `BackendKind`, `TextureHandle`, `RendererSpec`,
  `RendererStats`, `GraphicsCapabilities`.

Rules:

- **Nothing above `RendererBackend` may include a Vulkan, nvrhi or OpenGL header.** The editor and
  the runtime deal in `TextureHandle`, never in backend textures.
- **The backend owns the window.** Vulkan needs `GLFW_NO_API`, OpenGL needs a 4.0 core context, so
  the facade creates the window with the hints of the chosen backend. Call `Renderer::GetWindow()`;
  do not create windows anywhere else.
- **Backends own their Dear ImGui bindings.** The editor calls `BeginUiFrame`/`EndUiFrame`/
  `RenderUi(capture)`; each backend has its own ImGui renderer (NVRHI, or OpenGL).
- **Report unsupported features, never silently skip them.** Fill `GraphicsCapabilities` in
  `Init` and log `DescribeCapabilities()`; a user on old hardware must see what was disabled.
- **Selection**: `RendererSpec::Backend` (`Auto` prefers Vulkan, falls back to OpenGL). `--backend
  vulkan|opengl` on the editor and the runtime, `VELA_BACKEND` for everything else.
- `docs/OpenGLBackend.md` records the target hardware, the GL 4.0 baseline and the feature parity
  table. Update it when either backend changes what it supports.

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
  ground grid (editor only) -> opaque (depth `LessOrEqual`, no depth write) -> transparent ->
  bloom -> tonemap -> composite. The prepass owns depth writes; the opaque pass relies on it.
- **Editor aids reach the renderer only through `RenderView`.** `RenderView::ShowGrid` defaults to
  false, and `RenderScene(scene)` (what the runtime and an exported game call) builds its view from
  the entity camera, so a shipped build can never draw the grid. The grid itself is a fullscreen
  triangle in both backends that intersects the view ray with `y = 0` and blends before the opaque
  pass, so geometry always wins over it and it needs no geometry or depth writes.
- Every render target is `RGBA16_FLOAT` until the tonemap writes `RGBA8_UNORM`.
- Vulkan clip space is Y-down with NDC z in `[0, 1]`; the viewport flip is handled in the renderer,
  so shaders use the usual GL-style `gl_Position` and `v_TexCoord.y` reads top-down.

## Editor

`VelaEditor` is the authoring front end. It is deliberately thin: it holds no scene state of its
own and every action goes through `EditorState`, which wraps `Vela::Cli::CommandProcessor`. That is
what makes the editor fully agent-drivable — if a feature is only reachable from a panel, it is a
bug, because the CLI cannot do it either.

- `EditorState` owns the scene, the selection (a `UUID`, so it survives undo), the undo/redo stacks,
  the gizmo mode, play mode and the console. Panels call it; it never calls panels.
- `EditorCamera` is a free-flying first person camera, the way Unity drives its scene view: yaw and
  pitch are the whole orientation, so looking never moves the camera and flying never turns it.
  `Look`, `Fly`, `Pan`, `Dolly` and `Focus` are the API, and it renders through the same `RenderView`
  the runtime uses. `Fly` follows the complete view direction, not a flattened one: looking down and
  holding forward dives, looking up climbs, and strafing follows the camera's right vector. Moving
  never touches yaw or pitch. Hold the right button to look (the cursor is captured for the duration), middle
  drag pans, the wheel dollies, WASD/QE fly with Shift as a speed boost, `F` frames the selection
  and `Ctrl+G` toggles the ground grid.
- `GizmoController` (`Editor/src/Editor/GizmoController.{h,cpp}`) owns every ImGuizmo call. It draws
  before picking so the click that grabs a handle never re-selects what is behind it, and it reports
  `IsDragging()` so camera input stands down while an entity is being dragged. A drag is one undo
  step. `GizmoController::BeginFrame()` must run once per frame.
- `ImGuiRenderer` is the only place that talks to Dear ImGui. It owns the context, the font atlas
  upload, the pipeline and the draw-list replay.
- The UI composites itself: `Renderer::SetCompositeToSwapchain(false)` hands the swapchain to the
  editor, which clears it and draws the UI over the scene. The scene is still rendered into the
  display texture, which the viewport shows with `ImGui::Image`.

### Verifying the editor without a display

CI has no window, so the editor can render its entire UI offscreen. Use this whenever you touch a
panel, the gizmo, or the ImGui backend:

```bash
cd build/bin
./VelaEditor --headless --frames 5 --screenshot ui.png                       # empty scene
./VelaEditor --headless --scene Scenes/EngineShowcase.velascene \
    --select Mover --frames 5 --screenshot ui.png                            # gizmo + inspector
./VelaEditor --headless --scene Scenes/EngineShowcase.velascene \
    --play --frames 60 --screenshot play.png                                 # play mode
```

Flags: `--scene`, `--select <name>`, `--play`, `--frames`, `--screenshot`, `--width`, `--height`,
`--headless`, `--no-vsync`, `--validation`, `--assets`, `--export <dir>`. `--frames` also works with a
window, so interactive runs can be scripted.

`--export <dir>` needs no window at all: it loads the scene through `EditorState`, writes the package
with the same `ExportGame` the File menu calls and exits non-zero on failure, so shipping is scriptable
from the editor binary as well as from `VelaCli`.

Look at the PNG. A correct frame has a menu bar, the toolbar with `Play`, the three panels and a lit
viewport; a black or empty image means the backend regressed, not that "the test passed".

### The downloadable editor build

The Windows job packages `vela-editor-windows` on every run: `VelaEditor.exe`, `vulkan-1.dll`, the
C++ runtime DLLs, the whole `Assets/` tree (shaders and the showcase scene), `README.txt` and a
`Launch VelaEditor.cmd` that opens the sample scene. It then proves the package works by running it
headless from a PATH without the Vulkan SDK, so `vulkan-1.dll` must come from the folder, and by
asserting the render, the loaded scene and an error-free log. Windows runners have no GPU, so the
smoke test installs Mesa's lavapipe as the ICD. Keep the package self-sufficient: a file that is
missing there is missing for the user.

## ImGui backend invariants (learned the hard way)

- **NVRHI flips the viewport for us.** `nvrhi::Viewport` is converted to a negative-height Vulkan
  viewport (`VKViewportWithDXCoords`), so NDC +1 is the *top* of the screen. The ImGui projection
  therefore negates y (`2 / (top - bottom)`); the "Vulkan style" `2 / (bottom - top)` renders the UI
  upside down.
- **The viewport is the whole display, the scissor is the clip rect.** Mapping the projection into a
  per-command viewport squeezes every panel's content into its own clip rect (text looks compressed
  and mirrored). Keep one full-screen viewport and push `nvrhi::Rect(minX, maxX, minY, maxY)` — note
  the argument order, it is not `left, top, right, bottom`.
- **ImGui vertex and index buffers cannot be volatile.** `nvrhi` only allows `isVolatile` on constant
  buffers, and `createBuffer` silently returns null otherwise; `writeBuffer` then dereferences null.
  Use plain buffers with `initialState = VertexBuffer/IndexBuffer` and rewrite them each frame.
- **`VertexBufferBinding` is `{buffer, slot, offset}` — there is no stride.** The stride comes from
  the input layout; putting `sizeof(ImDrawVert)` in the third field shifts every vertex by one and
  scrambles the whole UI.
- **Dear ImGui 1.93 uses `ImTextureData` requests.** Set `ImGuiBackendFlags_RendererHasTextures` and
  pump `drawData->Textures` inside `Render` (the list is rebuilt at `EndFrame`, so a pump in
  `NewFrame` sees nothing). `GetTexDataAsRGBA32` and `SetTexID` on the atlas are obsolete.
- **Draw the scene before the UI.** `RenderScene` can recreate its targets; an `ImGui::Image` of a
  texture captured before that points at freed memory and crashes inside `createBindingSet`.
- **`ImGuizmo::BeginFrame()` must be called every frame.** ImGuizmo latches "the mouse is over a
  handle" into `mbOverGizmoHotspot`, and that flag is *only* cleared by `BeginFrame()`. Skip the call
  and the handles respond to the first hover and never again: `IsOver()` stays true, so ray tests
  and picking reject every click. `GizmoController::BeginFrame()` exists to make that call and the
  gizmo tests fail if it is removed.
- **Clicking a bare ImGui window moves it.** A viewport is a plain `ImGui::Begin` window, so a left
  click on empty space sets `ActiveId` to the window's move id, which makes ImGuizmo's
  `CanActivate` fail. That is why the gizmo is driven through `GizmoController` rather than read
  straight from `ImGuizmo` state in the viewport panel.
- **The display texture is upright.** The fullscreen composite shader flips `v_TexCoord`, not the
  render target, so `ImGui::Image` needs no V flip. Adding one renders the scene upside down.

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
- `export` is the shipping path (see below); it reads the scene from disk, so `scene save` comes first.

## Exporting a game

`Vela::GameExporter` (`Engine/src/Vela/Game/GameExporter`) cooks a saved scene into a folder that runs
on its own: the runtime binary renamed after the game, the assets the scene reaches, the engine shader
bytecode and a `game.velaconfig` the runtime reads when it starts without arguments. `VelaCli export`,
`VelaEditor --export <dir>` and `EditorState::ExportGame` (File > Export Game, `Ctrl+E`) are thin
wrappers over it.

- **The dependency walk is generic on purpose.** Asset references are discovered by walking every
  quoted string in the scene, prefab, material and Lua files and keeping the ones that exist under the
  asset root, so a new asset type needs no exporter change. glTF sidecars are read from the model's
  `uri` fields because those paths never pass through the asset system.
- **Shaders always ship.** `ShaderLibrary` loads `Shaders/*.spv` through the asset root at runtime, so
  every export carries the whole bytecode folder even though no scene names it.
- **Re-exporting clears the asset tree.** A stale file from a previous build must never end up in a
  package, so `<out>/Assets` is removed before it is written.
- **The scene must live under the asset root.** The config stores a logical path and the runtime
  resolves it against `<out>/Assets`, so a scene outside the root is refused instead of producing a
  package that cannot start.
- **The editor never ships.** `VelaPlayer` links only the engine library; nothing in the export path
  copies editor state or code. Do not add an editor dependency to `Vela` to make packaging easier.
- **A package is one executable plus one asset folder.** The runtime binary is copied under the game's
  name, keeping its extension (`EngineShowcase.exe` on Windows), so the folder reads as the game and
  not as the engine. A Windows target still needs the MSVC runtime and a Vulkan loader, and every
  target needs a Vulkan 1.2+ driver.
- **CI publishes the package.** The Linux job uploads `vela-showcase-linux` and the Windows job uploads
  `vela-showcase-windows` (built with `VelaCli export`, no GPU needed), so a runnable `.exe` can be
  downloaded from an Actions run without a Windows machine.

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

## Windowed path and diagnostics

The headless path (`--headless`) renders offscreen: it never creates a swapchain, presents an image or
composites the UI onto a window. Bugs that only live in that path are invisible to `VelaTests` and to a
headless screenshot, so anything touching the swapchain, presentation or UI compositing must be
verified with a real window:

```bash
cd build/bin
VELA_VULKAN_VALIDATION=1 xvfb-run -a -s "-screen 0 1600x900x24" \
  ./VelaEditor --scene Scenes/EngineShowcase.velascene --frames 10 --screenshot TestOutput/windowed.png
```

CI runs exactly that on Linux and a windowed `--validation` run of the packaged Windows editor, and both
jobs fail on any `[ERROR]` line. Keep it that way: a passing headless run is not evidence that the
editor opens.

Invariants that cost real debugging time:

- **`ResourceStates::Common` is `VK_IMAGE_LAYOUT_UNDEFINED` in NVRHI.** It means "contents are
  discarded", so it is valid only as the *before* state (`beginTrackingTextureState`) and never as the
  target of a `setTextureState` call. A transition *to* it is rejected by the validation layers
  (`newLayout is VK_IMAGE_LAYOUT_UNDEFINED`) and corrupts the image on real drivers. Leave a texture in
  a real state and let `ReadbackTexture` restore the initial one.
- **Every binding layout uses `directOffsets`.** The shaders declare bindings explicitly, so NVRHI's
  HLSL register-space offsets must be disabled (`setShaderResourceOffset(0).setSamplerOffset(0)...`).
  Without it a sampler lands at slot 128 while the shader reads slot 1: lavapipe tolerates it, Windows
  drivers reject the descriptor set.
- **Depth targets start in `DepthWrite`.** Create them with `CreateDepthTexture`; a depth image created
  as `RenderTarget` gets a colour attachment layout, which is invalid.
- **Swapchain images are wrapped native textures.** Name them, and remember NVRHI does not rename
  handles it did not create, so validation messages for them carry no debug name.

Diagnostics are part of the product, because a double-clicked editor has no console:

- Every run writes `VelaEditor.log` next to the executable (falling back to the temp directory when that
  folder is read only); `--log <path>` overrides it. `Log` flushes the file for warnings and errors, so
  a crash still leaves the tail on disk.
- A failing start or a non-zero exit is surfaced in a dialog on Windows naming the log file; the same
  text goes to stderr everywhere else. Windows builds also log unhandled exceptions and `std::terminate`.
- Add a `VELA_CORE_INFO` line for each startup stage (window, instance, device, swapchain, UI, scene).
  A user log then shows which stage failed without a debugger.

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
- `Editor.*` covers `EditorState` (undo, selection, property round-trip, scene files, console) and
  `EditorCamera`. `EditorApp.HeadlessRunRendersTheUiToPng` boots the real editor headless, renders
  three frames of the showcase scene with a selection and asserts a non-trivial PNG came out. Panels,
  gizmos and the ImGui backend are covered by that test plus the screenshots above.
- `Export.*` covers the cook: the dependency walk (what the showcase reaches, what it must not carry,
  material/script recursion), the written folder (config, assets, runtime, packaged scene reloads) and
  the error paths. `GameConfig.*` pins the manifest format the runtime and the exporter share.
- `Picking.*` covers `Vela::Picking::RaycastScene` (hit, miss, nearest, world transform, hidden meshes)
  and `EditorState::PickEntity`, which is what a viewport click runs.
- Rendered images are written to `build/bin/TestOutput/*.png` for inspection.

## Workflow

- Do not look outside the repository for reference implementations.
- Keep changes focused; no drive-by refactors in the same commit as a fix.
- Before committing: build clean (warnings are errors), run `./VelaTests`, and review the diff against
  the style rules above.
