-- Destroys its own entity after a fixed lifetime.
local Lifetime = {}

Lifetime.seconds = 3.0

function Lifetime:OnCreate()
    self.age = 0.0
end

function Lifetime:OnUpdate(dt)
    self.age = self.age + dt
    if self.age >= self.seconds then
        self.entity:Destroy()
    end
end

return Lifetime
