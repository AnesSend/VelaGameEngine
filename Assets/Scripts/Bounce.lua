-- Kicks a dynamic body upwards once it starts, used by the showcase scene.
local Bounce = {}

Bounce.impulse = { 0.0, 5.0, 0.0 }

function Bounce:OnCreate()
    if self.entity:HasComponent("RigidBody") then
        self.entity:ApplyImpulse(self.impulse[1], self.impulse[2], self.impulse[3])
    else
        Vela.Warn("Bounce requires a RigidBody on " .. self.entity:GetName())
    end
end

return Bounce
