---
name: vela-export
description: Package a Vela scene into a distributable game folder - cook the assets the scene reaches, ship the runtime renamed after the game with a game.velaconfig, upload the package so a Windows .exe can be downloaded, and verify the build runs standalone. Use when asked to export, package, build, download or ship a Vela game.
triggers:
- export game
- package game
- ship game
- build distributable
- game.velaconfig
---

# Shipping a Vela game

An export is a folder that runs on its own. It holds the game executable (the runtime binary renamed
after the game), an `Assets/` tree with only the files the scene reaches, and a `game.velaconfig` that
tells the runtime which scene to start. The runtime reads that config when it is started without
arguments, so the packaged game needs no CLI and no launcher script.

```
Exports/EngineShowcase/
  EngineShowcase        # EngineShowcase.exe on Windows
  game.velaconfig
  Assets/
    Scenes/EngineShowcase.velascene
    Models/*.gltf
    Materials/*.velamat
    Textures/*.png
    Scripts/*.lua
    Prefabs/*.velaprefab
    HDRI/*.hdr
    Shaders/*.spv        # always shipped, loaded by ShaderLibrary at runtime
```

## Export from the command line

```bash
cd build/bin
./VelaCli --scene Scenes/EngineShowcase.velascene --command "export output=/tmp/Showcase name=Showcase"
./VelaCli --scene Scenes/EngineShowcase.velascene --command "export"   # -> Exports/EngineShowcase
```

Options: `output=<dir>`, `name=<title>`, `width=<px>`, `height=<px>`. The scene must be saved first:
`export` reads the file from disk, it does not serialize the in-memory scene. A relative `output`
resolves against the working directory, never against the asset root.

## Export from the editor

`File > Export Game` (or `Ctrl+E`) writes `Exports/<scene name>` relative to the working directory and
prints the result in the console. It refuses to run when the scene has never been saved.

The executable keeps the runtime's extension and takes the game's name, sanitized for the file
system (`My Game: v2/3` becomes `My_Game__v2_3`), so a package never ships as `VelaPlayer`.

## Download a build

CI packages the showcase on every run, so a runnable build can be downloaded from the Actions run
without a local machine of that platform:

| Artifact | Platform | Entry point |
| --- | --- | --- |
| `vela-showcase-windows` | Windows x64 | `EngineShowcase.exe` |
| `vela-showcase-linux` | Ubuntu 24.04 | `./EngineShowcase` |

```bash
gh run download --name vela-showcase-windows --dir EngineShowcase   # from the repo checkout
```

The Windows build is produced by the Windows job, which only builds and exports (no GPU on the
runner); export needs no Vulkan device, so it runs there. The downloaded folder is the whole package:
double click the executable, no install step.

## Verify the package

Always run the exported folder, not just the export command:

```bash
cd /tmp/Showcase
./EngineShowcase --headless --frames 90 --screenshot shot.png
```

The player prints a JSON summary. A healthy package has `"failedScripts": 0`, a non-zero `"entities"`
count and `"screenshot"` pointing at a written file. Look at the PNG: an empty or black frame means an
asset did not travel (usually a texture or the HDRI).

## Rules that keep exports correct

- **References are found by walking the files.** Every quoted string in the scene, prefabs, materials
  and Lua scripts that resolves to an asset under the asset root is packaged, plus everything those
  assets reference in turn. A path that does not exist is skipped, so a typo in a script does not break
  the export - but it also will not be packaged, so `scene validate` first.
- **Assets are addressed logically.** Use `Models/Cube.gltf`, never an absolute path; an absolute path
  survives the export as an absolute path on the author's machine.
- **Keep model sidecars next to the model.** glTF buffers and images are found through the model's
  `uri` fields; a model that cannot be parsed makes the exporter copy its whole folder instead.
- **The scene must live under `Assets/`.** The config stores a logical path and the runtime resolves it
  inside the package, so a scene outside the root is rejected.
- **The editor is not part of the output.** `VelaPlayer` links only the engine library; there is no
  editing, no ImGui and no scene saving in a shipped build.
- **Re-exporting is safe.** The asset tree of the target folder is cleared first, so removed assets do
  not linger in the package.
