-- Slides the entity back and forth along X around its start position.
local Mover = {}

Mover.speed = 2.0
Mover.distance = 3.0

function Mover:OnCreate()
    self.origin = self.entity:GetPosition()
    self.direction = 1.0
end

function Mover:OnUpdate(dt)
    local position = self.entity:GetPosition()
    position.x = position.x + self.speed * self.direction * dt

    if position.x > self.origin.x + self.distance then
        self.direction = -1.0
    elseif position.x < self.origin.x - self.distance then
        self.direction = 1.0
    end

    self.entity:SetPosition(position)
end

return Mover
