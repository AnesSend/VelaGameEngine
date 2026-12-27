#pragma once

#include "Vela/Math/Math.h"
#include "Vela/Renderer/Camera.h"
#include "Vela/Renderer/Renderer.h"

namespace Vela
{
    // The viewport camera. It orbits a focus point, which is what a level editor
    // wants: framing an object and flying around it without losing the target.
    class EditorCamera
    {
    public:
        EditorCamera();

        void SetViewportSize(uint32_t width, uint32_t height);
        uint32_t GetViewportWidth() const { return m_Width; }
        uint32_t GetViewportHeight() const { return m_Height; }

        // Angles are in radians. Positive yaw turns right, positive pitch looks up.
        void Orbit(float deltaYaw, float deltaPitch);
        // Moves the focus point in the camera's screen plane, in world units.
        void Pan(float deltaRight, float deltaUp);
        // Multiplicative zoom; positive values move closer.
        void Dolly(float amount);
        // Free flight in camera space, used by the WASD keys.
        void Move(const Vector3& localDelta);

        void Focus(const Vector3& point, float radius = 1.0f);
        void SetTarget(const Vector3& point) { m_Target = point; }
        void SetDistance(float distance);
        void SetYawPitch(float yaw, float pitch);

        const Vector3& GetTarget() const { return m_Target; }
        Vector3 GetPosition() const;
        float GetYaw() const { return m_Yaw; }
        float GetPitch() const { return m_Pitch; }
        float GetDistance() const { return m_Distance; }

        // Pushes the orbit state into the Camera and describes the frame.
        RenderView GetRenderView() const;
        const Camera& GetCamera() const { return m_Camera; }

        static constexpr float MinDistance = 0.05f;
        static constexpr float MaxDistance = 5000.0f;
        static constexpr float MaxPitch = 1.55334f; // 89 degrees
        static constexpr float FieldOfView = 60.0f;

    private:
        Vector3 ComputePosition() const;
        Vector3 ComputeForward() const;
        Vector3 ComputeRight() const;

        Vector3 m_Target{0.0f, 1.0f, 0.0f};
        float m_Yaw = 0.7f;
        float m_Pitch = 0.35f;
        float m_Distance = 9.0f;
        uint32_t m_Width = 1280;
        uint32_t m_Height = 720;
        mutable Camera m_Camera;
    };
}
