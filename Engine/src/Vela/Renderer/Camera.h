#pragma once

#include "Vela/Math/Math.h"

namespace Vela
{
    class Scene;
    class Entity;

    // Camera used by the renderer, the editor viewport and gameplay code.
    class Camera
    {
    public:
        Camera() = default;

        void SetPerspective(float fieldOfViewDegrees, float nearClip, float farClip);
        void SetOrthographic(float size, float nearClip, float farClip);
        void SetViewportSize(uint32_t width, uint32_t height);

        void SetPosition(const Vector3& position) { m_Position = position; }
        void SetRotation(const Quaternion& rotation) { m_Rotation = rotation; }
        void SetRotationEulerDegrees(const Vector3& eulerDegrees);
        void SetTransform(const Transform& transform);

        const Vector3& GetPosition() const { return m_Position; }
        const Quaternion& GetRotation() const { return m_Rotation; }

        Vector3 GetForward() const;
        Vector3 GetRight() const;
        Vector3 GetUp() const;

        Matrix4 GetViewMatrix() const;
        Matrix4 GetProjectionMatrix() const;
        Matrix4 GetViewProjectionMatrix() const;
        Matrix4 GetInverseViewProjectionMatrix() const;

        bool IsPerspective() const { return m_Perspective; }
        float GetFieldOfView() const { return m_FieldOfView; }
        float GetNearClip() const { return m_NearClip; }
        float GetFarClip() const { return m_FarClip; }
        float GetOrthographicSize() const { return m_OrthographicSize; }
        float GetAspectRatio() const { return m_AspectRatio; }
        uint32_t GetViewportWidth() const { return m_Width; }
        uint32_t GetViewportHeight() const { return m_Height; }

        Ray ScreenPointToRay(const Vector2& pixel) const;

        // Builds a camera from the transform and CameraComponent of an entity.
        static Camera FromEntity(const Scene& scene, Entity entity);

    private:
        void UpdateProjection() const;

        Vector3 m_Position{0.0f, 0.0f, 5.0f};
        Quaternion m_Rotation{1.0f, 0.0f, 0.0f, 0.0f};
        bool m_Perspective = true;
        float m_FieldOfView = 60.0f;
        float m_OrthographicSize = 10.0f;
        float m_NearClip = 0.1f;
        float m_FarClip = 1000.0f;
        float m_AspectRatio = 16.0f / 9.0f;
        uint32_t m_Width = 1280;
        uint32_t m_Height = 720;
        mutable Matrix4 m_Projection{1.0f};
        mutable bool m_ProjectionDirty = true;
    };
}
