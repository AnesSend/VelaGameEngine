#include "VelaPch.h"

#include "Vela/Editor/EditorCamera.h"

#include <glm/gtx/quaternion.hpp>

namespace Vela
{
    EditorCamera::EditorCamera()
    {
        m_Camera.SetPerspective(FieldOfView, 0.05f, 5000.0f);
        m_Camera.SetViewportSize(m_Width, m_Height);
    }

    void EditorCamera::SetViewportSize(uint32_t width, uint32_t height)
    {
        m_Width = std::max(width, 1u);
        m_Height = std::max(height, 1u);
        m_Camera.SetViewportSize(m_Width, m_Height);
    }

    void EditorCamera::Rotate(float deltaYaw, float deltaPitch)
    {
        m_Yaw = std::remainder(m_Yaw + deltaYaw, glm::two_pi<float>());
        m_Pitch = std::clamp(m_Pitch + deltaPitch, -MaxPitch, MaxPitch);
    }

    void EditorCamera::Move(const Vector3& input, float deltaTime, float speedMultiplier)
    {
        if (deltaTime <= 0.0f || speedMultiplier <= 0.0f || glm::length2(input) <= 1e-8f)
            return;

        const Vector3 right = GetRight();
        const Vector3 forward = GetForward();
        Vector3 direction = right * input.x + Vector3(0.0f, input.y, 0.0f) + forward * input.z;
        const float directionLength = glm::length(direction);
        if (directionLength <= 1e-6f)
            return;

        direction /= directionLength;
        m_Position += direction * (m_MoveSpeed * speedMultiplier * deltaTime);
    }

    void EditorCamera::Focus(const Vector3& point, float distance)
    {
        m_Position = point - GetForward() * std::max(distance, 0.1f);
    }

    void EditorCamera::SetYawPitch(float yaw, float pitch)
    {
        m_Yaw = std::remainder(yaw, glm::two_pi<float>());
        m_Pitch = std::clamp(pitch, -MaxPitch, MaxPitch);
    }

    void EditorCamera::SetMoveSpeed(float speed)
    {
        m_MoveSpeed = std::max(speed, 0.0f);
    }

    void EditorCamera::SetFastMoveMultiplier(float multiplier)
    {
        m_FastMoveMultiplier = std::max(multiplier, 1.0f);
    }

    void EditorCamera::SetMouseSensitivity(float sensitivity)
    {
        m_MouseSensitivity = std::max(sensitivity, 0.0f);
    }

    Vector3 EditorCamera::GetForward() const
    {
        const float cosPitch = std::cos(m_Pitch);
        return glm::normalize(Vector3(std::sin(m_Yaw) * cosPitch, std::sin(m_Pitch),
            -std::cos(m_Yaw) * cosPitch));
    }

    Vector3 EditorCamera::GetRight() const
    {
        return glm::normalize(Vector3(std::cos(m_Yaw), 0.0f, std::sin(m_Yaw)));
    }

    RenderView EditorCamera::GetRenderView() const
    {
        const Vector3 forward = GetForward();
        const Vector3 right = GetRight();
        const Vector3 up = glm::normalize(glm::cross(right, forward));
        m_Camera.SetPosition(m_Position);
        m_Camera.SetRotation(glm::quatLookAtRH(forward, up));
        m_Camera.SetViewportSize(m_Width, m_Height);

        RenderView view = RenderView::FromCamera(m_Camera);
        view.Width = m_Width;
        view.Height = m_Height;
        return view;
    }
}
