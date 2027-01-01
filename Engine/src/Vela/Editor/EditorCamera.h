#pragma once

#include "Vela/Math/Math.h"
#include "Vela/Renderer/Camera.h"
#include "Vela/Renderer/Renderer.h"

namespace Vela
{
    class EditorCamera
    {
    public:
        EditorCamera();

        void SetViewportSize(uint32_t width, uint32_t height);
        uint32_t GetViewportWidth() const { return m_Width; }
        uint32_t GetViewportHeight() const { return m_Height; }

        void Rotate(float deltaYaw, float deltaPitch);
        void Move(const Vector3& input, float deltaTime, float speedMultiplier = 1.0f);
        void Focus(const Vector3& point, float distance = 3.0f);
        void SetPosition(const Vector3& position) { m_Position = position; }
        void SetYawPitch(float yaw, float pitch);
        void SetMoveSpeed(float speed);
        void SetFastMoveMultiplier(float multiplier);
        void SetMouseSensitivity(float sensitivity);

        const Vector3& GetPosition() const { return m_Position; }
        Vector3 GetForward() const;
        Vector3 GetRight() const;
        float GetYaw() const { return m_Yaw; }
        float GetPitch() const { return m_Pitch; }
        float GetMoveSpeed() const { return m_MoveSpeed; }
        float GetFastMoveMultiplier() const { return m_FastMoveMultiplier; }
        float GetMouseSensitivity() const { return m_MouseSensitivity; }

        RenderView GetRenderView() const;
        const Camera& GetCamera() const { return m_Camera; }

        static constexpr float MaxPitch = 1.55334f;
        static constexpr float FieldOfView = 60.0f;
        static constexpr float DefaultMoveSpeed = 8.0f;
        static constexpr float DefaultFastMoveMultiplier = 3.0f;
        static constexpr float DefaultMouseSensitivity = 0.0025f;

    private:
        Vector3 m_Position{0.0f, 2.0f, 9.0f};
        float m_Yaw = 0.0f;
        float m_Pitch = 0.0f;
        float m_MoveSpeed = DefaultMoveSpeed;
        float m_FastMoveMultiplier = DefaultFastMoveMultiplier;
        float m_MouseSensitivity = DefaultMouseSensitivity;
        uint32_t m_Width = 1280;
        uint32_t m_Height = 720;
        mutable Camera m_Camera;
    };
}
