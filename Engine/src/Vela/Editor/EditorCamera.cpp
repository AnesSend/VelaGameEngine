#include "VelaPch.h"

#include "Vela/Editor/EditorCamera.h"

#include <glm/gtx/quaternion.hpp>

namespace Vela
{
    EditorCamera::EditorCamera()
    {
        m_Camera.SetPerspective(FieldOfView, NearClip, FarClip);
        m_Camera.SetViewportSize(m_Width, m_Height);

        // Opens framed on the world origin, looking slightly down at it.
        Focus(Vector3(0.0f, 1.0f, 0.0f), m_FocusDistance * 0.5f);
    }

    void EditorCamera::SetViewportSize(uint32_t width, uint32_t height)
    {
        m_Width = std::max(width, 1u);
        m_Height = std::max(height, 1u);
        m_Camera.SetViewportSize(m_Width, m_Height);
    }

    void EditorCamera::SetYawPitch(float yaw, float pitch)
    {
        m_Yaw = yaw;
        m_Pitch = std::clamp(pitch, -MaxPitch, MaxPitch);
    }

    void EditorCamera::Look(float deltaYaw, float deltaPitch)
    {
        m_Yaw += deltaYaw;
        m_Pitch = std::clamp(m_Pitch + deltaPitch, -MaxPitch, MaxPitch);
    }

    void EditorCamera::Fly(const Vector3& input, float deltaTime, bool fast)
    {
        if (deltaTime <= 0.0f)
            return;

        const float length = glm::length(input);
        if (length <= 1e-6f)
            return;

        const Vector3 direction = input / length;
        const float scale = m_MoveSpeed * deltaTime * (fast ? FastMoveMultiplier : 1.0f);
        m_Position += (GetRight() * direction.x + Vector3(0.0f, 1.0f, 0.0f) * direction.y +
            ComputeHorizontalForward() * direction.z) * scale;
    }

    void EditorCamera::Pan(float deltaRight, float deltaUp)
    {
        m_Position += GetRight() * deltaRight + Vector3(0.0f, 1.0f, 0.0f) * deltaUp;
    }

    void EditorCamera::Dolly(float amount)
    {
        m_Position += GetForward() * amount;
    }

    void EditorCamera::Focus(const Vector3& point, float radius)
    {
        const float halfFieldOfView = glm::radians(FieldOfView) * 0.5f;
        // Back off far enough for the sphere to sit inside the vertical field of view,
        // with some room around it so focused objects do not touch the viewport edges.
        const float distance = std::max(1.5f * std::max(radius, 0.1f) / std::sin(halfFieldOfView), MinFocusDistance);
        m_FocusDistance = distance;
        m_Position = point - GetForward() * distance;
    }

    Vector3 EditorCamera::GetTarget() const
    {
        return m_Position + GetForward() * m_FocusDistance;
    }

    void EditorCamera::SetMoveSpeed(float unitsPerSecond)
    {
        m_MoveSpeed = std::clamp(unitsPerSecond, MinMoveSpeed, MaxMoveSpeed);
    }

    Vector3 EditorCamera::GetForward() const
    {
        const float cosPitch = std::cos(m_Pitch);
        return Vector3(-cosPitch * std::sin(m_Yaw), std::sin(m_Pitch), -cosPitch * std::cos(m_Yaw));
    }

    Vector3 EditorCamera::GetRight() const
    {
        const Vector3 forward = GetForward();
        const Vector3 right = glm::cross(forward, Vector3(0.0f, 1.0f, 0.0f));
        // Looking straight up or down leaves forward parallel to world up, where the
        // cross product collapses; the pitch clamp keeps us just short of it, but the
        // fallback keeps the basis well defined for any state a caller sets.
        if (glm::length(right) < 1e-5f)
            return Vector3(std::cos(m_Yaw), 0.0f, -std::sin(m_Yaw));

        return glm::normalize(right);
    }

    Vector3 EditorCamera::ComputeHorizontalForward() const
    {
        const Vector3 forward = GetForward();
        const Vector3 horizontal(forward.x, 0.0f, forward.z);
        const float length = glm::length(horizontal);
        if (length < 1e-5f)
            return Vector3(0.0f, 0.0f, -1.0f);

        return horizontal / length;
    }

    RenderView EditorCamera::GetRenderView() const
    {
        m_Camera.SetPosition(m_Position);
        m_Camera.SetRotation(glm::quatLookAtRH(GetForward(), Vector3(0.0f, 1.0f, 0.0f)));
        m_Camera.SetViewportSize(m_Width, m_Height);

        RenderView view = RenderView::FromCamera(m_Camera);
        view.Width = m_Width;
        view.Height = m_Height;
        return view;
    }
}
