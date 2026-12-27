# OpenGL backend

Vela renders through Vulkan by default. This document records why an OpenGL backend
exists, which hardware it targets, what that hardware can actually do, and what the
engine gives up on it. Read it before changing anything under
`Engine/src/Vela/Renderer`.

## Why a second backend

The Vulkan backend requires **Vulkan 1.3** plus the 1.2 features `timelineSemaphore`,
`bufferDeviceAddress` and `descriptorIndexing` (`VulkanContext::SupportsRequiredFeatures`).
That is a hard floor of 2021-era hardware and drivers. GPUs that are otherwise perfectly
usable for editor work, such as the Intel HD Graphics 4000, never receive a Vulkan driver
at all, so the editor cannot start on them.

## Target hardware: Intel HD Graphics 4000

Ivy Bridge GT2, launched 2012. Device IDs `0x0162` / `0x0166`, 16 EUs (128 FP32 lanes),
650-1150 MHz, roughly 0.4 TFLOPS FP32, no dedicated VRAM (DVMT shared system memory).

| API | Support |
| --- | --- |
| Direct3D | 11.1, feature level 11_0 |
| OpenGL (Windows, Intel driver) | **4.0** |
| OpenGL (macOS, Apple driver) | 4.1 |
| OpenGL (Linux, Mesa i965) | 4.2, OpenGL ES 3.0 |
| OpenCL | 1.2 |
| Vulkan | none from Intel; Mesa's `anv` targets Gen7.5 (Haswell) and newer |

Source: the Ivy Bridge table in Wikipedia's *List of Intel graphics processing units*
(<https://en.wikipedia.org/wiki/List_of_Intel_graphics_processing_units>), cross-checked
against the API versions the engine itself demands.

The consequence for the engine: **the minimum version that works on all three desktop
platforms is OpenGL 4.0 with GLSL 4.00.** The backend targets exactly that and refuses to
start below it with a clear message.

### Baseline: OpenGL 4.0 core, GLSL 4.00

Available and used:

- Vertex array objects, uniform buffer objects, sampler objects (3.0-3.3, core in 4.0)
- Explicit vertex attribute locations (`layout(location = n) in`) and fragment outputs
- Depth textures, `sampler2DShadow`, 3D/cube textures, cube map arrays
- `RGBA16F` colour-renderable framebuffers (HDR pipeline) and `GL_FRAMEBUFFER_SRGB`
- Instanced rendering, `glDrawElementsBaseVertex`, transform feedback (unused)
- Multiple render targets (the prepass writes world normal + position)

Deliberately not used, because it is missing on Windows' 4.0 driver:

| Feature | Version | Consequence |
| --- | --- | --- |
| `layout(binding = n)` on samplers, UBOs | 4.2 (`ARB_shading_language_420pack`) | sampler units set with `glUniform1i`, blocks bound with `glUniformBlockBinding` |
| Immutable texture storage | 4.2 (`ARB_texture_storage`) | `glTexImage2D`, or `glTexStorage*` when available |
| Compute shaders, SSBOs | 4.3 | no GPU-driven or compute post processing |
| `glDebugMessageCallback` | 4.3 (`KHR_debug`) | used only when the extension is present |
| Explicit uniform locations | 4.3 | uniforms looked up by name and cached |
| SPIR-V shaders | 4.6 (`ARB_gl_spirv`) | GLSL sources compiled by the driver at runtime |

Required extensions beyond core 4.0: none. Optional, used when present:
`GL_ARB_texture_filter_anisotropic` (quality), `GL_KHR_debug` or
`GL_ARB_debug_output` (validation output), `GL_EXT_texture_compression_s3tc`
(BC1/BC3 textures, present on every desktop GPU of this era).

## What is Vulkan-specific in the current renderer

Everything below lives in `Engine/src/Vela/Renderer` and `Engine/src/Vela/ImGui`; nothing
outside those folders touches a graphics API.

| Concept | Vulkan (NVRHI) | OpenGL 4.0 equivalent |
| --- | --- | --- |
| Shader artifact | SPIR-V built by `glslangValidator`, `#version 460` with `set=`/`push_constant` | GLSL 4.00 text compiled at runtime |
| Resource binding | descriptor sets, binding layouts | UBO binding points, texture units |
| Small per-draw constants | push constants | UBO (`PerObject`) |
| Surface | `VK_KHR_swapchain`, acquire/present semaphores | default framebuffer, `glfwSwapBuffers` |
| Render targets | render passes + framebuffers | FBOs |
| Synchronisation | explicit image layouts, barriers, timeline semaphores | implicit, driver tracked |
| Command recording | command lists submitted to a queue | immediate state machine |
| Texture readback | `copyTextureToBuffer` + fence | `glReadPixels` from the FBO |

The shaders are the largest portability boundary: the Vulkan sources use Vulkan-only
syntax (`layout(set = 0, binding = 1)`, `layout(push_constant)`, `gl_VertexIndex`), so the
OpenGL backend ships its own GLSL 4.00 sources under `Assets/Shaders/GL`. The shared
*constants* stay in `RendererTypes.h` so both backends describe the same scene.

## Feature parity

| Feature | Vulkan backend | OpenGL 4.0 backend |
| --- | --- | --- |
| Forward PBR (GGX, metallic/roughness, IBL) | yes | yes |
| Directional + point lights, fog | yes | yes |
| Cascaded soft shadow maps | 3 cascades, 2048, PCF | 1 cascade, 1024, 3x3 PCF |
| Image based lighting from HDR | irradiance + prefiltered cube + BRDF LUT | same, at 32 / 128 / 128 |
| HDR pipeline, ACES tonemap, sRGB | yes | yes |
| Skybox | yes | yes |
| Transparent sorting | yes | yes |
| SSAO | yes | **off** (reported at startup) |
| Bloom | yes | **off** (reported at startup) |
| MSAA | off | off (available behind a flag) |
| Editor UI (Dear ImGui) | NVRHI backend | OpenGL 3.3 backend |
| Screenshots / readback | yes | yes |
| Headless rendering | offscreen textures | hidden window + FBO |

Advanced features that are unavailable are reported at startup, not silently skipped:

```
[INFO] [RENDER] OpenGL backend: Mesa Intel(R) HD Graphics 4000 (GL 4.0, GLSL 4.00)
[WARN] [RENDER] SSAO is not available on the OpenGL backend
[WARN] [RENDER] Bloom is not available on the OpenGL backend
```

## Validation status

- CI renders both backends headless on Mesa `llvmpipe` (OpenGL 4.5) on Linux, and runs the
  editor windowed with validation on both. That proves the code path works, not that it
  works on Ivy Bridge.
- **Intel HD Graphics 4000 compatibility is unverified until the engine has been run on
  that hardware.** Do not advertise it before then. `VelaEditor --backend opengl
  --log editor.log` is the command to run on such a machine; the log records the GL
  version, the renderer string, the extensions the backend used and every feature it
  disabled.
- The OpenGL backend logs the driver and version it found on every start, so a bug report
  from old hardware is diagnosable without a debugger.
