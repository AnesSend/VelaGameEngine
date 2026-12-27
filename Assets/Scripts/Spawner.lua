-- Drops a crate prefab on an interval, demonstrating runtime entity creation.
local Spawner = {}

Spawner.interval = 0.5
Spawner.prefab = "Prefabs/Crate.velaprefab"

function Spawner:OnCreate()
    self.elapsed = 0.0
    self.spawned = 0
    Vela.Log("Spawner active on " .. self.entity:GetName())
end

function Spawner:OnUpdate(dt)
    self.elapsed = self.elapsed + dt
    if self.elapsed < self.interval then
        return
    end

    self.elapsed = 0.0

    -- Spread the crates out deterministically so they do not stack in one column.
    local lane = (self.spawned % 5) - 2
    local origin = self.entity:GetPosition()
    local crate = Vela.SpawnPrefab(self.prefab, origin.x + lane * 0.9, origin.y + 2.0, origin.z)
    if crate then
        crate:SetName("Crate_" .. self.spawned)
        self.spawned = self.spawned + 1
    end
end

return Spawner
