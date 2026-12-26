#pragma once

#include "Vela/Core/Json.h"
#include "Vela/Math/Math.h"

namespace Vela
{
    // JSON conversion helpers shared by the scene serializer, materials and
    // project files. Vectors serialize as compact arrays.

    inline json ToJson(const Vector2& value) { return json::array({value.x, value.y}); }
    inline json ToJson(const Vector3& value) { return json::array({value.x, value.y, value.z}); }
    inline json ToJson(const Vector4& value) { return json::array({value.x, value.y, value.z, value.w}); }

    inline Vector2 Vector2FromJson(const json& value, const Vector2& fallback = Vector2(0.0f))
    {
        if (!value.is_array() || value.size() < 2)
            return fallback;
        return Vector2(value[0].get<float>(), value[1].get<float>());
    }

    inline Vector3 Vector3FromJson(const json& value, const Vector3& fallback = Vector3(0.0f))
    {
        if (!value.is_array() || value.size() < 3)
            return fallback;
        return Vector3(value[0].get<float>(), value[1].get<float>(), value[2].get<float>());
    }

    inline Vector4 Vector4FromJson(const json& value, const Vector4& fallback = Vector4(0.0f))
    {
        if (!value.is_array() || value.size() < 4)
            return fallback;
        return Vector4(value[0].get<float>(), value[1].get<float>(), value[2].get<float>(), value[3].get<float>());
    }

    inline json ToJson(const Transform& transform)
    {
        return json{{"Translation", ToJson(transform.Translation)},
                    {"Rotation", ToJson(transform.Rotation)},
                    {"Scale", ToJson(transform.Scale)}};
    }

    inline Transform TransformFromJson(const json& value)
    {
        Transform transform;
        if (!value.is_object())
            return transform;

        if (value.contains("Translation"))
            transform.Translation = Vector3FromJson(value["Translation"]);
        if (value.contains("Rotation"))
            transform.Rotation = Vector3FromJson(value["Rotation"]);
        if (value.contains("Scale"))
            transform.Scale = Vector3FromJson(value["Scale"], Vector3(1.0f));
        return transform;
    }

    inline json ToJson(const Bounds& bounds)
    {
        return json{{"Min", ToJson(bounds.Min)}, {"Max", ToJson(bounds.Max)}};
    }

    inline Bounds BoundsFromJson(const json& value)
    {
        Bounds bounds;
        if (!value.is_object())
            return bounds;
        if (value.contains("Min"))
            bounds.Min = Vector3FromJson(value["Min"]);
        if (value.contains("Max"))
            bounds.Max = Vector3FromJson(value["Max"]);
        return bounds;
    }
}
