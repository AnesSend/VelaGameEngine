#include "VelaPch.h"

#include "Vela/Math/Math.h"

namespace Vela
{
    bool AxisAlignedBox::Contains(const Vector3& point) const
    {
        return point.x >= Min.x && point.x <= Max.x && point.y >= Min.y && point.y <= Max.y &&
            point.z >= Min.z && point.z <= Max.z;
    }

    AxisAlignedBox AxisAlignedBox::TransformBounds(const AxisAlignedBox& localBounds, const Matrix4& transform)
    {
        AxisAlignedBox result;
        result.Min = Vector3(std::numeric_limits<float>::max());
        result.Max = Vector3(-std::numeric_limits<float>::max());
        for (int i = 0; i < 8; ++i)
        {
            const Vector3 corner((i & 1) ? localBounds.Max.x : localBounds.Min.x, (i & 2) ? localBounds.Max.y : localBounds.Min.y,
                (i & 4) ? localBounds.Max.z : localBounds.Min.z);
            result.Min = glm::min(result.Min, Vector3(transform * Vector4(corner, 1.0f)));
            result.Max = glm::max(result.Max, Vector3(transform * Vector4(corner, 1.0f)));
        }
        return result;
    }

    bool Math::DecomposeTransform(const Matrix4& matrix, Vector3& translation, Quaternion& rotation, Vector3& scale)
    {
        translation = Vector3(matrix[3]);

        scale.x = glm::length(Vector3(matrix[0]));
        scale.y = glm::length(Vector3(matrix[1]));
        scale.z = glm::length(Vector3(matrix[2]));

        if (scale.x < SingularEpsilon || scale.y < SingularEpsilon || scale.z < SingularEpsilon)
            return false;

        Matrix3 rotationMatrix(matrix);
        rotationMatrix[0] /= scale.x;
        rotationMatrix[1] /= scale.y;
        rotationMatrix[2] /= scale.z;

        if (glm::determinant(rotationMatrix) < 0.0f)
        {
            scale *= -1.0f;
            rotationMatrix = -rotationMatrix;
        }

        rotation = glm::normalize(glm::quat_cast(rotationMatrix));
        return true;
    }

    Matrix4 Transform::GetMatrix() const
    {
        return Math::ComposeTransform(Translation, GetQuaternion(), Scale);
    }

    Quaternion Transform::GetQuaternion() const
    {
        return glm::normalize(glm::quat(Radians(Rotation)));
    }

    void Transform::SetFromMatrix(const Matrix4& matrix)
    {
        Quaternion rotation;
        Vector3 translation;
        Vector3 scale;
        if (!Math::DecomposeTransform(matrix, translation, rotation, scale))
            return;

        Translation = translation;
        Rotation = Degrees(glm::eulerAngles(rotation));
        Scale = scale;
    }

    Vector3 Transform::GetForward() const
    {
        return Math::SafeNormalize(glm::mat3(GetMatrix()) * Vector3(0.0f, 0.0f, -1.0f), Vector3(0.0f, 0.0f, -1.0f));
    }

    Vector3 Transform::GetRight() const
    {
        return Math::SafeNormalize(glm::mat3(GetMatrix()) * Vector3(1.0f, 0.0f, 0.0f), Vector3(1.0f, 0.0f, 0.0f));
    }

    Vector3 Transform::GetUp() const
    {
        return Math::SafeNormalize(glm::mat3(GetMatrix()) * Vector3(0.0f, 1.0f, 0.0f), Vector3(0.0f, 1.0f, 0.0f));
    }
}
