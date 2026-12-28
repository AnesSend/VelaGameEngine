---
name: vela-editor
description: Work on the Vela editor UI - panels, gizmo, ImGui backend - and verify it without a display. Use when changing EditorApp, EditorState, EditorCamera or ImGuiRenderer, or when a screenshot has to prove the editor still renders.
triggers:
- vela editor
- editor ui
- imgui
- headless screenshot
- gizmo
---

# The Vela editor

`VelaEditor` = `EditorApp` (window, panels, input) + `EditorState` (model) + `ImGuiRenderer` (backend).
The editor owns no scene state: panels call `EditorState`, which wraps the same
`Cli::CommandProcessor` commands that `VelaCli` exposes. Never add behaviour to a panel that the CLI
cannot do.

| File | Role |
| --- | --- |
| `Editor/src/Editor/EditorApp.cpp` | Window, frame loop, panels, input, screenshots |
| `Engine/src/Vela/Editor/EditorState.cpp` | Scene, selection, undo/redo, play mode, console |
| `Engine/src/Vela/Editor/EditorCamera.cpp` | Free-fly camera, produces the viewport `RenderView` |
| `Editor/src/Editor/GizmoController.cpp` | ImGuizmo handles, drag state, one undo step per drag |
| `Engine/src/Vela/ImGui/ImGuiRenderer.cpp` | Dear ImGui context, atlas upload, pipeline, draw replay |
| `Assets/Shaders/ImGui.vert/.frag` | UI shader; the projection comes in as a push constant |

## Verify without a display

The editor renders its whole UI into an offscreen `RGBA8` target, so no window and no display are
needed. Always look at the PNG afterwards.

```bash
cmake --build build -j 16
cd build/bin
./VelaEditor --headless --scene Scenes/EngineShowcase.velascene \
    --select Mover --frames 5 --screenshot ui.png
./VelaEditor --headless --scene Scenes/EngineShowcase.velascene \
    --play --frames 60 --screenshot play.png
./VelaEditor --scene Scenes/EngineShowcase.velascene --export Exports/Showcase   # no window needed
```

A good frame has the menu bar, the toolbar, the hierarchy (12 entities), the inspector with the
selected entity's components, the console and a lit viewport. A black image, a missing panel or
compressed/mirrored text means the backend regressed.

`--frames` also works with a window, so an interactive session can be scripted the same way.

## Download the editor

CI publishes `vela-editor-windows` on every run: the executable, `vulkan-1.dll`, the C++ runtime,
the `Assets/` tree with the showcase scene, `README.txt`, `Launch VelaEditor.cmd` and the
`smoke-test.png` render produced by that run.

```bash
gh run download --name vela-editor-windows --dir VelaEditor
```

The package needs only a Vulkan 1.2 driver; the loader and the C++ runtime are inside it. The job
runs the packaged folder headless with Mesa lavapipe before uploading, so a broken package fails CI
instead of reaching a user.

## Panel layout

Fixed docks, no docking branch: the toolbar spans the top under the menu bar, the hierarchy is
`280px` on the left, the inspector `360px` on the right, the console `190px` at the bottom and the
viewport takes what is left. Each panel is a `Begin`/`End` pair with `NoMove | NoResize | NoCollapse`.

The scene is rendered with the viewport size from the *previous* frame; the layout settles in one
frame, which keeps the frame loop free of a second layout pass.

## Keyboard

`Ctrl+S` save, `Ctrl+Z`/`Ctrl+Y` undo/redo, `Ctrl+N` new scene, `Ctrl+G` toggle the ground grid,
`Del` delete selection, `Space` toggle play, `F` frame selection, right **hold** to look (cursor is
captured while held), middle drag pan, wheel dolly, `WASD`/`QE` fly, `Shift` boosts the fly speed.
Guard shortcuts with `!io.WantTextInput`.

## The viewport camera and the gizmo

- `EditorCamera` is a first person camera, not an orbit rig: yaw/pitch is all the orientation state.
  `Look` rotates in place, `Fly` moves along the **full** view direction (`W` dives when you look
  down, climbs when you look up) and along the camera right vector for strafing, never changing the
  orientation, and `Focus` backs off along the current view direction. Do not flatten the forward
  vector onto the ground plane; `EditorCamera.LookingDownAndUpMovesForwardDownAndUp` guards it. Add new input to `EditorApp::UpdateCameraInput`
  and keep camera motion out of the way while `m_Gizmo.IsDragging()`.
- All ImGuizmo calls live in `GizmoController`. It draws before picking, reports `IsOver()` (latched)
  so a click on a handle never re-picks the scene, and wraps a drag in one undo group.
  `GizmoController::BeginFrame()` must run once per frame: it is the only thing that clears
  ImGuizmo's sticky hover flag. `Tests/src/GizmoTests.cpp` fails if you drop it.

## Backend rules that break the UI

These cost real debugging time; do not "simplify" them away.

- One full-screen viewport per frame, clip rects go to the **scissor**:
  `nvrhi::Rect(minX, maxX, minY, maxY)` (not left/top/right/bottom). Using a per-command viewport
  squeezes each panel's content into its own clip rect.
- The projection negates y (`2 / (top - bottom)`): NVRHI already converts the viewport to Vulkan
  (negative height, y down), so an extra "Vulkan" flip inverts the whole UI.
- ImGui vertex/index buffers are **not** volatile (NVRHI only allows that on constant buffers), and
  `VertexBufferBinding` has no stride field - the input layout supplies it.
- Dear ImGui 1.93: advertise `ImGuiBackendFlags_RendererHasTextures` and pump `drawData->Textures`
  inside `Render`. The atlas is updated, not created, per frame.
- Render the scene **before** `ImGui.BeginFrame()`; the panel image then points at this frame's
  display texture instead of a freed one.
- `ImGui::Image` of the display texture needs no V flip - the composite shader flips coordinates.

## Testing

`Tests/src/EditorTests.cpp` covers `EditorState` and `EditorCamera` directly, `Tests/src/GizmoTests.cpp`
drives the real ImGuizmo through a fake viewport (hover, click, drag, undo, picking veto), and
`EditorApp.HeadlessRunRendersTheUiToPng` boots the real application headless and asserts a non-trivial
PNG. Extend that test when you add a panel flag or a screenshot path.
