#pragma once

#include "Vela/Math/Math.h"
#include "Vela/Renderer/Camera.h"
#include "Vela/Renderer/Renderer.h"

namespace Vela
{
    // The viewport camera: a free-flying first person camera, the way Unity and
    // Unreal drive their scene view. Yaw and pitch are the complete orientation
    // state, so looking around never moves the camera and flying never turns it.
    class EditorCamera
    {
    public:
        EditorCamera();

        void SetViewportSize(uint32_t width, uint32_t height);
        uint32_t GetViewportWidth() const { return m_Width; }
        uint32_t GetViewportHeight() const { return m_Height; }

        void SetPosition(const Vector3& position) { m_Position = position; }
        const Vector3& GetPosition() const { return m_Position; }

        // Angles are in radians. Positive yaw turns right, positive pitch looks up.
        void SetYawPitch(float yaw, float pitch);
        // Mouse look. Rotates in place and clamps pitch, never translates.
        void Look(float deltaYaw, float deltaPitch);
        float GetYaw() const { return m_Yaw; }
        float GetPitch() const { return m_Pitch; }

        // One frame of flight. 'input' is in camera axes: x strafes right, z flies
        // forward along the horizontal forward direction so walking never dips when
        // looking up or down, y climbs along world up. Input is normalised first, so
        // diagonals are not faster than straight lines, and the travel distance scales
        // with deltaTime so the camera moves at the same speed at any frame rate.
        // 'fast' multiplies the speed, which is what the Shift key does.
        void Fly(const Vector3& input, float deltaTime, bool fast = false);
        // Slides the camera along its own right and up axes, in world units.
        void Pan(float deltaRight, float deltaUp);
        // Moves the camera along its view direction, in world units.
        void Dolly(float amount);

        // Backs the camera off along its current view direction until a sphere of
        // 'radius' around 'point' is framed. Focusing never changes the orientation.
        void Focus(const Vector3& point, float radius = 1.0f);
        // World point in the middle of the view, a Focus distance ahead.
        Vector3 GetTarget() const;

        void SetMoveSpeed(float unitsPerSecond);
        float GetMoveSpeed() const { return m_MoveSpeed; }

        Vector3 GetForward() const;
        Vector3 GetRight() const;

        // Pushes the camera state out and describes the frame.
        RenderView GetRenderView() const;
        const Camera& GetCamera() const { return m_Camera; }

        static constexpr float MinMoveSpeed = 0.05f;
        static constexpr float MaxMoveSpeed = 200.0f;
        static constexpr float FastMoveMultiplier = 4.0f;
        static constexpr float DefaultMoveSpeed = 6.0f;
        static constexpr float MinFocusDistance = 0.25f;
        static constexpr float MaxPitch = 1.55334f; // 89 degrees
        static constexpr float FieldOfView = 60.0f;
        static constexpr float NearClip = 0.05f;
        static constexpr float FarClip = 5000.0f;

    private:
        Vector3 ComputeHorizontalForward() const;

        Vector3 m_Position{0.0f};
        float m_Yaw = 0.7f;
        float m_Pitch = -0.35f;
        float m_MoveSpeed = DefaultMoveSpeed;
        float m_FocusDistance = 9.0f;
        uint32_t m_Width = 1280;
        uint32_t m_Height = 720;
        mutable Camera m_Camera;
    };
}
