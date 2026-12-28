#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtx/norm.hpp>
#include <glm/gtx/quaternion.hpp>

#include <limits>

namespace Vela
{
    using Vector2 = glm::vec2;
    using Vector3 = glm::vec3;
    using Vector4 = glm::vec4;
    using Matrix3 = glm::mat3;
    using Matrix4 = glm::mat4;
    using Quaternion = glm::quat;
    using Vector2Int = glm::ivec2;
    using Vector3Int = glm::ivec3;

    constexpr float Pi = 3.14159265358979323846f;
    constexpr float TwoPi = Pi * 2.0f;
    constexpr float HalfPi = Pi * 0.5f;
    constexpr float Epsilon = 1e-6f;

    // Degrees <-> radians helpers mirroring the Hazel naming conventions.
    inline float Radians(float degrees) { return glm::radians(degrees); }
    inline float Degrees(float radians) { return glm::degrees(radians); }
    inline Vector3 Radians(const Vector3& degrees) { return glm::radians(degrees); }
    inline Vector3 Degrees(const Vector3& radians) { return glm::degrees(radians); }

    struct Ray
    {
        Vector3 Origin{0.0f};
        Vector3 Direction{0.0f, 0.0f, -1.0f};

        Vector3 At(float distance) const { return Origin + Direction * distance; }
    };

    struct Bounds
    {
        Vector3 Min{std::numeric_limits<float>::max()};
        Vector3 Max{-std::numeric_limits<float>::max()};

        bool IsValid() const { return Min.x <= Max.x && Min.y <= Max.y && Min.z <= Max.z; }
        Vector3 Center() const { return (Min + Max) * 0.5f; }
        Vector3 Extents() const { return (Max - Min) * 0.5f; }
        Vector3 Size() const { return Max - Min; }

        void Expand(const Vector3& point)
        {
            Min = glm::min(Min, point);
            Max = glm::max(Max, point);
        }

        void Expand(const Bounds& other)
        {
            if (!other.IsValid())
                return;
            Min = glm::min(Min, other.Min);
            Max = glm::max(Max, other.Max);
        }

        // Transforms the eight corners and rebuilds an AABB around them.
        Bounds Transformed(const Matrix4& transform) const;

        // Slab test. Returns false when the ray misses, otherwise the distance
        // along the ray to the entry point (zero when the origin is inside).
        bool Intersects(const Ray& ray, float& outDistance) const;
    };

    // Axis aligned bounding box used for culling and picking.
    struct AxisAlignedBox
    {
        Vector3 Min{0.0f};
        Vector3 Max{0.0f};

        Vector3 Center() const { return (Min + Max) * 0.5f; }
        Vector3 Extents() const { return (Max - Min) * 0.5f; }
        Vector3 Size() const { return Max - Min; }
        bool Contains(const Vector3& point) const;

        static AxisAlignedBox FromCenterExtents(const Vector3& center, const Vector3& extents)
        {
            return AxisAlignedBox{center - extents, center + extents};
        }

        // Transforms the eight corners of the box and rebuilds an AABB.
        static AxisAlignedBox TransformBounds(const AxisAlignedBox& localBounds, const Matrix4& transform);
    };

    enum class Space
    {
        World = 0,
        Local
    };

    namespace Math
    {
        constexpr float SingularEpsilon = 1e-5f;

        inline Matrix4 ComposeTransform(const Vector3& translation, const Quaternion& rotation, const Vector3& scale)
        {
            return glm::translate(Matrix4(1.0f), translation) * glm::toMat4(rotation) *
                glm::scale(Matrix4(1.0f), scale);
        }

        // Decomposes a TRS matrix into translation, rotation and scale.
        bool DecomposeTransform(const Matrix4& matrix, Vector3& translation, Quaternion& rotation, Vector3& scale);

        inline bool NearlyEqual(float a, float b, float epsilon = 1e-4f)
        {
            return std::abs(a - b) <= epsilon * std::max(1.0f, std::max(std::abs(a), std::abs(b)));
        }

        inline bool NearlyEqual(const Vector3& a, const Vector3& b, float epsilon = 1e-4f)
        {
            return NearlyEqual(a.x, b.x, epsilon) && NearlyEqual(a.y, b.y, epsilon) && NearlyEqual(a.z, b.z, epsilon);
        }

        inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
        inline Vector3 Lerp(const Vector3& a, const Vector3& b, float t) { return glm::mix(a, b, t); }
        inline float Clamp01(float value) { return std::clamp(value, 0.0f, 1.0f); }

        inline Vector3 SafeNormalize(const Vector3& value, const Vector3& fallback = Vector3(0.0f))
        {
            const float length = glm::length(value);
            return length > Epsilon ? value / length : fallback;
        }

        // Distance from the ray origin to the plane (Vector4 = xyz normal, w = distance
        // from origin), or -1 when the ray is parallel or points away from the plane.
        inline float IntersectRayPlane(const Ray& ray, const Vector4& plane)
        {
            const Vector3 normal(plane);
            const float denominator = glm::dot(normal, ray.Direction);
            if (std::abs(denominator) < SingularEpsilon)
                return -1.0f;

            const float distance = (plane.w - glm::dot(normal, ray.Origin)) / denominator;
            return distance >= 0.0f ? distance : -1.0f;
        }

        inline Ray TransformRay(const Ray& ray, const Matrix4& transform)
        {
            Ray result;
            result.Origin = Vector3(transform * Vector4(ray.Origin, 1.0f));
            result.Direction = SafeNormalize(Vector3(transform * Vector4(ray.Direction, 0.0f)));
            return result;
        }
    }

    // Transform authored in the editor: euler angles in degrees and a cached
    // matrix that gameplay code can request at any time.
    struct Transform
    {
        Vector3 Translation{0.0f};
        Vector3 Rotation{0.0f};
        Vector3 Scale{1.0f};

        Matrix4 GetMatrix() const;
        Quaternion GetQuaternion() const;
        void SetFromMatrix(const Matrix4& matrix);

        Vector3 GetForward() const;
        Vector3 GetRight() const;
        Vector3 GetUp() const;
    };
}
