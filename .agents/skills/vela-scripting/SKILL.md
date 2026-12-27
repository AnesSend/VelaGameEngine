---
name: vela-scripting
description: Write Lua behaviour for Vela entities - lifecycle hooks, entity and component access, prefab spawning, raycasts, physics impulses. Use when implementing gameplay, adding a Script component to an entity, or debugging a script that does not run.
triggers:
- vela script
- lua script
- gameplay script
- OnUpdate
---

# Scripting Vela with Lua

Vela embeds Lua 5.4. An entity plays a script when it has a `Script` component
(`component add Player Script script=Scripts/Player.lua`). Scripts live in `Assets/Scripts`, are
hot-loaded when play mode starts, and run on the fixed 1/60 s tick.

## Script shape

A script file returns a table. Every instance of the entity gets its own table that inherits from it,
so `self` holds per-entity state and the script table holds defaults and methods:

```lua
local Spinner = {}

Spinner.degreesPerSecond = 90.0   -- shared default, overridable per instance

function Spinner:OnCreate()
    self.angle = 0.0              -- per-entity field
end

function Spinner:OnUpdate(dt)
    self.angle = self.angle + self.degreesPerSecond * dt
    local rotation = self.entity:GetRotation()
    self.entity:SetRotation(rotation.x, self.angle, rotation.z)
end

function Spinner:OnDestroy()
    Vela.Log("spinner stopped on " .. self.entity:GetName())
end

return Spinner
```

- `OnCreate`, `OnUpdate(dt)` and `OnDestroy` are optional.
- Returning anything other than a table is an error; the instance is reported as failed in
  `script list` and the file is not retried.
- `self.entity` is the owning entity handle, `self.name` is the entity name at creation time.
- Per-entity tuning: read it from a component (`self.entity:GetComponentProperty("RigidBody", "mass")`)
  or from the entity name. There are no per-entity script properties yet.

## Global API (`Vela.*`)

| Call | Result |
| --- | --- |
| `Vela.Log(...)` / `Vela.Warn(...)` / `Vela.Error(...)` | Write to the engine log, values are tab separated |
| `Vela.CreateEntity(name)` | New entity with a `Transform` |
| `Vela.Destroy(entity)` | Deferred destruction, same as `entity:Destroy()` |
| `Vela.FindEntity(name)` | Entity or `nil` |
| `Vela.FindEntityByUUID("hex")` | Entity or `nil` |
| `Vela.GetEntityCount()` | Number of live entities |
| `Vela.SpawnPrefab(path[, x, y, z])` | Instantiate `Assets/Prefabs/Foo.velaprefab`; its scripts start on the next tick |
| `Vela.Raycast(x, y, z, dx, dy, dz, max)` | `nil` or `{ entity, position, normal, distance }` |
| `Vela.GetGravity()` / `Vela.SetGravity(x, y, z)` | World gravity |
| `Vela.GetDeltaTime()` | Length of the current fixed tick |

Vectors are returned as `{ x = , y = , z = }` tables. Every setter also accepts three numbers, so
`SetPosition(1, 2, 3)` and `SetPosition({ x = 1, y = 2, z = 3 })` are both valid.

## Entity API

| Method | Notes |
| --- | --- |
| `IsValid()`, `GetUUID()`, `GetName()`, `SetName(name)` | |
| `Destroy()` | Deferred: the handle stays valid for the rest of the tick |
| `GetParent()`, `SetParent(entity or nil)` | Detaches when passed `nil` |
| `GetChildCount()`, `GetChild(index)` | 1-based, like Lua tables |
| `GetPosition()`, `SetPosition(x, y, z)` | World space |
| `GetLocalPosition()`, `SetLocalPosition(x, y, z)` | Parent space |
| `GetRotation()`, `SetRotation(x, y, z)` | World space, degrees |
| `GetScale()`, `SetScale(x, y, z)` / `SetScale(s)` | Local scale |
| `HasComponent(type)`, `AddComponent(type)`, `RemoveComponent(type)` | Type names match the CLI |
| `GetComponent(type)` | Table of every property, or `nil` |
| `SetComponent(type, table)` | Applies the keys it knows, errors on unknown ones |
| `GetComponentProperty(type, key)`, `SetComponentProperty(type, key, value)` | Single value |
| `GetVelocity()`, `SetVelocity(x, y, z)` | Requires a `RigidBody` |
| `ApplyImpulse(x, y, z)`, `ApplyForce(x, y, z)` | Requires a `RigidBody` |

Component types: `Transform`, `Relationship`, `MeshRenderer`, `Camera`, `DirectionalLight`,
`PointLight`, `RigidBody`, `BoxCollider`, `SphereCollider`, `Script`, `AudioSource`, `AudioListener`.
Enum properties accept their CLI names (`"Kinematic"`, `"aces"`, ...) and read back the same way.

`SetComponent` requires the component to exist; call `AddComponent` first. Lua type errors and
unknown properties raise a Lua error, which marks the script failed for the rest of the session.

## Execution model

- `PlaySession` tick: `OnUpdate` for every instance, then the physics step, at a fixed 1/60 s.
- Destruction is deferred to the end of the tick, so creating and destroying entities inside
  `OnUpdate` is safe.
- A script attached during the session (by a script, the CLI or the editor) starts on the next tick
  and receives `OnCreate` then.
- An error in `OnCreate`, `OnUpdate` or a Lua call marks that instance failed; other scripts keep
  running. The engine never silently swallows the error: it is logged with the script path and line.

## Verifying scripts without a window

```bash
cd build/bin
./VelaCli --scene Scenes/EngineShowcase.velascene --command "simulate 3" \
  --command "script list" --command "entity info Bouncer"
./VelaPlayer Scenes/EngineShowcase.velascene --headless --frames 120 --screenshot TestOutput/play.png
```

`simulate` reports `failedScripts`, which must be `0`. `Tests/src/ScriptingTests.cpp` shows how to
unit test a script with `ScriptEngine::RunString` or a temporary script file.
