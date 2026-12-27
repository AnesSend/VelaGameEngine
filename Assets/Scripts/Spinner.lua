-- Rotates the entity around its local up axis every frame.
local Spinner = {}

Spinner.degreesPerSecond = 90.0

function Spinner:OnUpdate(dt)
    local rotation = self.entity:GetRotation()
    self.entity:SetRotation(rotation.x, rotation.y + self.degreesPerSecond * dt, rotation.z)
end

return Spinner
