# Vela project memory

- Engine: C++20, CMake, Vulkan via NVRHI, GLFW, glm; vendored deps under `ThirdParty/` (no network at build time).
- Build: `cmake -S . -B build && cmake --build build -j 16`; tests: `cd build/bin && ./VelaTests`.
  Headless Vulkan runs on lavapipe (`llvmpipe`), no GPU/display needed. 51 tests, ~2s.
- Renderer pitfalls that cost a day (see `.agents/skills/vela-renderer-debug`):
  - Push constants only reach a shader if the pipeline's binding layout declares
    `BindingLayoutItem::PushConstants`. Missing => zero model matrix => geometry at a point.
  - lavapipe resolves implicit-LOD `texture()` to NaN when screen-space derivatives are zero
    (flat normal). Bloom then spreads NaN over the frame => black screen. Use `textureLod(..., 0.0)`
    for IBL/shadow/SSAO/skybox lookups.
- Scene: entities always get Transform + Relationship components on creation; destroying a parent
  destroys its children; `Scene::GetComponent` asserts when the component is missing, so command
  code must check `HasComponent` first.
- Authoring surface for agents: `Vela::Cli::CommandProcessor` (`Engine/src/Vela/Cli`) driven by
  `VelaCli`. Scene/prefab paths resolve against the asset root, screenshot paths do not.
- Git: user.name openhands; repo has no remote configured. `TheCherno/AIGameEngine` is not
  accessible with the provided token (404); token owner is `AnesSend`.
