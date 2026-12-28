# Vela project memory

- Engine: C++20, CMake, Vulkan via NVRHI, GLFW, glm; vendored deps under `ThirdParty/` (no network at build time).
- Build: `cmake -S . -B build && cmake --build build -j 16`; tests: `cd build/bin && ./VelaTests`.
  Headless Vulkan runs on lavapipe (`llvmpipe`), no GPU/display needed. 139 tests, ~4s.
- Renderer pitfalls that cost a day (see `.agents/skills/vela-renderer-debug`):
  - Push constants only reach a shader if the pipeline's binding layout declares
    `BindingLayoutItem::PushConstants`. Missing => zero model matrix => geometry at a point.
  - lavapipe resolves implicit-LOD `texture()` to NaN when screen-space derivatives are zero
    (flat normal). Bloom then spreads NaN over the frame => black screen. Use `textureLod(..., 0.0)`
    for IBL/shadow/SSAO/skybox lookups.
- Two renderer backends since M3: `Renderer` facade + `VulkanRenderer` / `OpenGLRenderer`
  (`Engine/src/Vela/Renderer/OpenGLRenderer.cpp`). GL needs SSAO/bloom disabled and follows
  strict sampler-unit rules on llvmpipe; quirks are listed in `docs/OpenGLBackend.md`
  ("Driver notes") and in the 2026-12-26 daily log. Parity test:
  `Renderer.OpenGLAndVulkanRenderTheSameScene` (MAD ~12.8, tolerance 24).
- Vulkan IBL shaders must not flip `v_TexCoord.y`: `Fullscreen.vert` already does, so a second
  flip mirrors the whole environment cube (this shipped for a while and looked plausible).
- Play mode is one code path: `PlaySession` (scripts -> fixed 1/60 s physics tick) is driven by
  `VelaPlayer`, `VelaCli simulate` and the gameplay tests. Component/property names live only in
  `Vela/Scene/ComponentProperties` (CLI + Lua both call it).
- Authoring writes: `VelaCli`/`VelaPlayer` resolve the asset root to `<exe dir>/Assets`, i.e. the
  staged `build/bin/Assets` that the build re-copies from `Assets/`. Use `--assets ../Assets` when
  a command must write into the repository.
- Volatile constant buffers need bounded frames in flight (3 event-query slots in `Renderer::Data`);
  otherwise NVRHI logs "maxVersions ... is insufficient" forever. See AGENTS.md.
- Scene: entities always get Transform + Relationship components on creation; destroying a parent
  destroys its children; `Scene::GetComponent` asserts when the component is missing, so command
  code must check `HasComponent` first.
- Authoring surface for agents: `Vela::Cli::CommandProcessor` (`Engine/src/Vela/Cli`) driven by
  `VelaCli`. Scene/prefab paths resolve against the asset root, screenshot paths do not.
- Git: remote `origin` = https://github.com/AnesSend/VelaGameEngine (private), branch `main`.
  `TheCherno/AIGameEngine` is NOT accessible with this token (404) - do not push there.
- CI (`.github/workflows/ci.yml`): ubuntu-24.04 builds, runs all tests and smoke-tests VelaCli;
  windows-2022 only builds (no GPU, no software Vulkan ICD on GitHub Windows runners).
  Linux needs `glslang-tools` (shader compile) and `mesa-common-dev` (imgui wants GL/gl.h).
  Windows needs the Vulkan SDK via choco plus `VULKAN_SDK`/PATH exported from C:\VulkanSDK\*.
  Third-party include dirs are SYSTEM so /WX and -Werror only judge our own code.
- This dev container once lost `mesa-vulkan-drivers` (all renderer tests then fail with
  "Failed to create Vulkan instance (-9)"). Fix: `sudo apt-get update && sudo apt-get install
  mesa-vulkan-drivers` - the package index must be refreshed first.
- Editor: `VelaEditor` = `EditorApp` (in static lib `vela_editor`, so tests can boot it) + `EditorState`
  (model, wraps `Cli::CommandProcessor`) + `ImGuiRenderer` (NVRHI backend). Headless verification:
  `./VelaEditor --headless --scene Scenes/EngineShowcase.velascene --select Mover --frames 5
  --screenshot ui.png` (`--play` also works). Always look at the PNG.
- Shipping: `GameExporter` (`Engine/src/Vela/Game`) cooks a saved scene into `<out>/VelaPlayer` +
  `<out>/Assets` + `<out>/game.velaconfig`. Dependency walk = every quoted string in
  `.velascene/.velaprefab/.velamat/.lua` that exists under the asset root, plus glTF `uri` sidecars,
  plus all `Shaders/*.spv`. Re-export wipes `<out>/Assets`; the scene must live under the asset root.
  Surfaces: `VelaCli export`, editor File > Export Game (Ctrl+E), `VelaEditor --export <dir>`.
  The copied runtime is renamed after the game (keeps its extension: `EngineShowcase.exe`).
  CI publishes the packages as artifacts `vela-showcase-windows` / `vela-showcase-linux`
  (`gh run download --name vela-showcase-windows`); the GPU-less Windows runner can export because
  exporting never creates a Vulkan device.
- Downloadable editor: the Windows job assembles `vela-editor-windows` (exe + `vulkan-1.dll` +
  `vcruntime140*.dll`/`msvcp140.dll` + `Assets/` + README + `Launch VelaEditor.cmd`) and smoke tests it
  headless before upload. Windows runners have no GPU: lavapipe comes from
  `pal1000/mesa-dist-win` (pinned 26.3.3, `mesa3d-*-release-msvc.7z`, ~66 MB). `VK_DRIVER_FILES`/
  `VK_ICD_FILENAMES` alone were NOT enough (instance creation failed with -9); registering the ICD under
  `HKLM\SOFTWARE\Khronos\Vulkan\Drivers` plus putting `vulkan_lvp.dll` + the json next to the exe made
  it work. Loader DLL: `C:\Windows\System32\vulkan-1.dll` (the SDK dir has none).
- Picking: `Picking::RaycastScene` (`Scene/ScenePicking`) = mesh AABB (`Bounds::Transformed`) slab
  test in world space, no physics needed; `EditorState::PickEntity` is the click path and
  `VelaCli "scene pick <o> <d>"` the agent path. `Bounds::Intersects` returns distance 0 when the
  ray starts inside the box.
- Windows-only link traps (Linux links fine, so CI's Windows job is the only detector): a function
  named after a Win32 macro (`CopyFile`, `DeleteFile`, `MoveFile`, `CreateDirectory`, `DrawText`,
  `LoadImage`) gets renamed by `<Windows.h>` in TUs that include it, so declaration and definition
  disagree -> `LNK2019`. `FileSystem::CopyFileTo` was renamed for this.
- Tests that use `EditorState::ExportGame` need `VelaPlayer` next to `VelaTests`; `Tests/CMakeLists.txt`
  adds `add_dependencies(VelaTests VelaRuntime)` (target is `VelaRuntime`, output name `VelaPlayer`).
- ImGui backend traps (all documented in AGENTS.md): NVRHI already flips the viewport (projection must
  negate y), clip rects go to the scissor not a per-command viewport (`nvrhi::Rect(minX, maxX, minY,
  maxY)`), ImGui vertex/index buffers cannot be volatile, `VertexBufferBinding` has no stride field,
  Dear ImGui 1.93 pumps `drawData->Textures` inside `Render`, and the scene must be rendered before
  `ImGui::BeginFrame()` so the viewport image points at a live texture.

- OpenGL backend (`OpenGLRenderer`, llvmpipe on CI): sampler units must match the
  *declaration order* in the shader (all `sampler2D` first, cubes last); llvmpipe ignores
  `glUniform1i` for sampler units. Worse, it drops the unit of the **last declared sampler**
  (that sampler reads nothing => 0). `GL/PBR.frag` therefore declares a sacrificial
  `u_Reserved` last, sampled only on the never-taken `u_SkyParams.w < 0.0` path.
  Symptom of getting this wrong: shadow map samples 0 => shadow term 0 => directional light
  invisible while `glReadPixels` of the same map shows correct depths.
- `m_MaterialSampler` uses `GL_LINEAR_MIPMAP_LINEAR`: any material texture without mip levels
  is incomplete and samples as 0 (default 1x1 white/black/flat-normal must be created with
  mipmaps). Symptom: untextured materials lose roughness/AO.
- Do NOT flip rows in `ReadbackFramebuffer`: `GL/Tonemap.frag` already writes the LDR target
  top-down (it samples the bottom-up HDR target flipped). Flipping twice mirrors the scene.
- Open issue: OpenGL renders ~35 units brighter per channel than Vulkan (sky included), so the
  backend parity test sits at MAD ~26 against a 24 tolerance. Suspect the GL IBL generation
  (equirect->cube / irradiance / prefilter) rather than the PBR math - the two PBR shader
  bodies are otherwise identical.

- `ImGuizmo::BeginFrame()` must run once per editor frame: it is the only thing that clears
  ImGuizmo's sticky `mbOverGizmoHotspot`. Symptom of dropping it: gizmo handles work on the first
  hover and never again. All ImGuizmo calls live in `Editor/src/Editor/GizmoController`.
- Editor-only render aids go through `RenderView` flags (`ShowGrid`), never through backend state:
  `RenderScene(scene)` builds the view from the entity camera, so games and exports never see them.
  The grid is a fullscreen ray-plane pass between sky and opaque in both backends (`Assets/Shaders/
  Grid.frag` + `GL/Grid.frag`); its fade needs a per-level `fwidth` density term or the horizon
  turns into a grey band.
