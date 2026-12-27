---
name: vela-cli
description: Author Vela scenes from the command line with VelaCli - create entities, add and configure components, validate assets, save scenes and render screenshots. Use when building or editing a game or scene without a graphical editor, or when automating engine work.
triggers:
- vela cli
- VelaCli
- author scene
- build a game
---

# Authoring with VelaCli

`VelaCli` is the agent-facing surface of the editor: every authoring operation exists as a line
oriented command, so a whole scene can be built, validated, rendered and saved from a script.

## Invocation

```bash
cd build/bin
./VelaCli --command "scene new Demo"          # one command
./VelaCli --script session.vela               # a file of commands
./VelaCli --scene Scenes/Demo.velascene "entity list"
./VelaCli --assets ../Assets --script session.vela   # write into the source asset tree
cat session.vela | ./VelaCli                  # interactive, one command per line
```

Exit code is 0 on success, 1 when a command fails. Failed commands print `error: ...` on stderr.
`./VelaCli --help` prints the full command reference.

## Command set

```
scene new [name] | open <path> | save [path] | info | validate | env <key> <value>
scene pick <x,y,z> <dx,dy,dz>
entity create <name> [position=x,y,z] [parent=<entity>] | list | info | rename | parent | destroy
component add|set|remove|list <entity> <Type> [key=value ...]
prefab instantiate <path> [position=x,y,z] | save <entity> <path>
render screenshot <path.png> [width=] [height=]
physics info | raycast <x,y,z> <dx,dy,dz> <max> | gravity [x,y,z] | step [count]
script list | start <entity> | stop <entity> | run <path>
simulate <seconds>
export [output=<dir>] [name=<name>] [width=<px>] [height=<px>]
```

- `<entity>` is a name or a UUID.
- `scene info`, `entity list`, `entity info`, `component list`, `scene pick` and `scene validate` print
  JSON, so results can be parsed instead of scraped.
- `scene pick` answers with the nearest mesh under a ray (`hit`, `entity`, `uuid`, `distance`,
  `position`), which is the same selection a viewport click makes. It needs no physics body.
- Scene and prefab paths resolve against the asset root (`Assets/`); screenshot paths are plain
  filesystem paths.
- `physics`, `script` and `simulate` enter **play mode**: scripts run and physics steps until
  `scene new` or `scene open` replaces the scene. `simulate 2.5` advances 150 fixed steps
  (1/60 s) and answers with tick, body, script and failure counts.
- The staged asset root is `build/bin/Assets`, which the build refreshes from `Assets/`. Pass
  `--assets ../Assets` when a command writes files (prefabs, scenes) that belong in the repository.
- `export` packages the **saved** scene: it copies `VelaPlayer`, every asset the scene reaches and a
  `game.velaconfig` into the output folder (default `Exports/<scene name>`). The scene has to be on
  disk first, so run `scene save` before `export`. See the `vela-export` skill for the details.

## Typical loop

```
scene new Level
entity create Camera
component add Camera Camera primary=true fov=60
component set Camera Transform position=0,1.6,5 rotation=-10,0,0
entity create Sun
component add Sun DirectionalLight intensity=3
component set Sun Transform rotation=-50,-30,0
entity create Player
component add Player MeshRenderer mesh=Models/Cube.gltf material=Materials/Gold.velamat
component add Player RigidBody type=dynamic mass=1
component add Player BoxCollider halfExtents=0.5,0.5,0.5
component add Player Script script=Scripts/Player.lua
scene validate
simulate 2                                    # play it headless, check failedScripts == 0
render screenshot TestOutput/level.png width=320 height=240
scene save Scenes/Level.velascene
```

`scene validate` is the gate before saving: it reports missing meshes, materials, scripts and audio
clips as errors and structural problems (no camera, rigid body without a collider, more than one
primary camera) as warnings. Fix every error before committing a scene.

## Conventions

- One entity per logical object; use `entity parent` to build prefab-friendly hierarchies.
- Keep materials in `Assets/Materials` and reference them by logical path, never by absolute path.
- Add a `Camera` with `primary=true` to every scene, otherwise rendering fails.
- Screenshots are the fastest way to verify a scene change; check the pixels, not just the exit code.
