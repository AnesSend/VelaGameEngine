#include "VelaPch.h"

#include "Vela/Renderer/Camera.h"

#include "Vela/Scene/Scene.h"

namespace Vela
{
    void Camera::SetPerspective(float fieldOfViewDegrees, float nearClip, float farClip)
    {
        m_Perspective = true;
        m_FieldOfView = fieldOfViewDegrees;
        m_NearClip = nearClip;
        m_FarClip = farClip;
        m_ProjectionDirty = true;
    }

    void Camera::SetOrthographic(float size, float nearClip, float farClip)
    {
        m_Perspective = false;
        m_OrthographicSize = size;
        m_NearClip = nearClip;
        m_FarClip = farClip;
        m_ProjectionDirty = true;
    }

    void Camera::SetViewportSize(uint32_t width, uint32_t height)
    {
        m_Width = std::max(width, 1u);
        m_Height = std::max(height, 1u);
        m_AspectRatio = static_cast<float>(m_Width) / static_cast<float>(m_Height);
        m_ProjectionDirty = true;
    }

    void Camera::SetRotationEulerDegrees(const Vector3& eulerDegrees)
    {
        m_Rotation = Quaternion(Radians(eulerDegrees));
    }

    void Camera::SetTransform(const Transform& transform)
    {
        m_Position = transform.Translation;
        m_Rotation = Quaternion(Radians(transform.Rotation));
    }

    Vector3 Camera::GetForward() const
    {
        return m_Rotation * Vector3(0.0f, 0.0f, -1.0f);
    }

    Vector3 Camera::GetRight() const
    {
        return m_Rotation * Vector3(1.0f, 0.0f, 0.0f);
    }

    Vector3 Camera::GetUp() const
    {
        return m_Rotation * Vector3(0.0f, 1.0f, 0.0f);
    }

    void Camera::UpdateProjection() const
    {
        if (!m_ProjectionDirty)
            return;

        if (m_Perspective)
        {
            m_Projection = glm::perspective(Radians(m_FieldOfView), m_AspectRatio, m_NearClip, m_FarClip);
        }
        else
        {
            const float halfHeight = m_OrthographicSize * 0.5f;
            const float halfWidth = halfHeight * m_AspectRatio;
            m_Projection = glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, m_NearClip, m_FarClip);
        }

        m_ProjectionDirty = false;
    }

    Matrix4 Camera::GetViewMatrix() const
    {
        const Matrix4 transform = glm::translate(Matrix4(1.0f), m_Position) * glm::mat4_cast(m_Rotation);
        return glm::inverse(transform);
    }

    Matrix4 Camera::GetProjectionMatrix() const
    {
        UpdateProjection();
        return m_Projection;
    }

    Matrix4 Camera::GetViewProjectionMatrix() const
    {
        return GetProjectionMatrix() * GetViewMatrix();
    }

    Matrix4 Camera::GetInverseViewProjectionMatrix() const
    {
        return glm::inverse(GetViewProjectionMatrix());
    }

    Ray Camera::ScreenPointToRay(const Vector2& pixel) const
    {
        const float normalizedX = (pixel.x / static_cast<float>(m_Width)) * 2.0f - 1.0f;
        const float normalizedY = 1.0f - (pixel.y / static_cast<float>(m_Height)) * 2.0f;

        const Matrix4 inverseViewProjection = GetInverseViewProjectionMatrix();
        Vector4 nearPoint = inverseViewProjection * Vector4(normalizedX, normalizedY, 0.0f, 1.0f);
        Vector4 farPoint = inverseViewProjection * Vector4(normalizedX, normalizedY, 1.0f, 1.0f);
        nearPoint /= nearPoint.w;
        farPoint /= farPoint.w;

        Ray ray;
        ray.Origin = Vector3(nearPoint);
        ray.Direction = glm::normalize(Vector3(farPoint - nearPoint));
        return ray;
    }

    Camera Camera::FromEntity(const Scene& scene, Entity entity)
    {
        Camera camera;
        if (!entity.IsValid())
            return camera;

        const Matrix4 world = scene.GetWorldTransform(entity);
        Vector3 translation(0.0f);
        Quaternion rotation(1.0f, 0.0f, 0.0f, 0.0f);
        Vector3 scale(1.0f);
        Math::DecomposeTransform(world, translation, rotation, scale);

        camera.SetPosition(translation);
        camera.SetRotation(rotation);

        if (const CameraComponent* component = entity.TryGetComponent<CameraComponent>())
        {
            if (component->Orthographic)
                camera.SetOrthographic(component->OrthographicSize, component->NearClip, component->FarClip);
            else
                camera.SetPerspective(component->FieldOfView, component->NearClip, component->FarClip);
        }

        return camera;
    }
}
