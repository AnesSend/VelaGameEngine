#include "VelaPch.h"

#include "Vela/Editor/EditorCamera.h"

#include <glm/gtx/quaternion.hpp>

namespace Vela
{
    EditorCamera::EditorCamera()
    {
        m_Camera.SetPerspective(FieldOfView, 0.05f, 5000.0f);
        m_Camera.SetViewportSize(m_Width, m_Height);
        m_Camera.SetPosition(ComputePosition());
        m_Camera.SetRotation(glm::quatLookAtRH(ComputeForward(), Vector3(0.0f, 1.0f, 0.0f)));
    }

    void EditorCamera::SetViewportSize(uint32_t width, uint32_t height)
    {
        m_Width = std::max(width, 1u);
        m_Height = std::max(height, 1u);
        m_Camera.SetViewportSize(m_Width, m_Height);
    }

    void EditorCamera::Orbit(float deltaYaw, float deltaPitch)
    {
        m_Yaw += deltaYaw;
        m_Pitch = std::clamp(m_Pitch + deltaPitch, -MaxPitch, MaxPitch);
    }

    void EditorCamera::Pan(float deltaRight, float deltaUp)
    {
        m_Target += ComputeRight() * deltaRight + Vector3(0.0f, 1.0f, 0.0f) * deltaUp;
    }

    void EditorCamera::Dolly(float amount)
    {
        SetDistance(m_Distance * std::exp(-amount));
    }

    void EditorCamera::Move(const Vector3& localDelta)
    {
        m_Target += ComputeRight() * localDelta.x + Vector3(0.0f, 1.0f, 0.0f) * localDelta.y +
            ComputeForward() * localDelta.z;
    }

    void EditorCamera::Focus(const Vector3& point, float radius)
    {
        m_Target = point;
        SetDistance(std::max(radius, 0.1f) * 3.0f);
    }

    void EditorCamera::SetDistance(float distance)
    {
        m_Distance = std::clamp(distance, MinDistance, MaxDistance);
    }

    void EditorCamera::SetYawPitch(float yaw, float pitch)
    {
        m_Yaw = yaw;
        m_Pitch = std::clamp(pitch, -MaxPitch, MaxPitch);
    }

    Vector3 EditorCamera::GetPosition() const
    {
        return ComputePosition();
    }

    Vector3 EditorCamera::ComputePosition() const
    {
        const float cosPitch = std::cos(m_Pitch);
        const Vector3 offset(cosPitch * std::sin(m_Yaw), std::sin(m_Pitch), cosPitch * std::cos(m_Yaw));
        return m_Target + offset * m_Distance;
    }

    Vector3 EditorCamera::ComputeForward() const
    {
        return glm::normalize(m_Target - ComputePosition());
    }

    Vector3 EditorCamera::ComputeRight() const
    {
        return glm::normalize(glm::cross(ComputeForward(), Vector3(0.0f, 1.0f, 0.0f)));
    }

    RenderView EditorCamera::GetRenderView() const
    {
        const Vector3 position = ComputePosition();
        m_Camera.SetPosition(position);
        m_Camera.SetRotation(glm::quatLookAtRH(ComputeForward(), Vector3(0.0f, 1.0f, 0.0f)));
        m_Camera.SetViewportSize(m_Width, m_Height);

        RenderView view = RenderView::FromCamera(m_Camera);
        view.Width = m_Width;
        view.Height = m_Height;
        return view;
    }
}
