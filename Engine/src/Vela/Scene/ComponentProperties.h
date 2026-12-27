#pragma once

#include "Vela/Core/Base.h"
#include "Vela/Math/Math.h"
#include "Vela/Scene/Scene.h"

namespace Vela
{
    // A single component field as it travels between the engine, the command line
    // and the Lua bindings. Values keep their type so scripts receive numbers and
    // booleans instead of formatted strings.
    class PropertyValue
    {
    public:
        enum class Kind
        {
            None = 0,
            Bool,
            Number,
            Vector,
            Text
        };

        PropertyValue() = default;

        static PropertyValue FromBool(bool value)
        {
            return PropertyValue(Kind::Bool, value, 0.0, Vector3(0.0f), {});
        }

        static PropertyValue FromNumber(double value)
        {
            return PropertyValue(Kind::Number, false, value, Vector3(0.0f), {});
        }

        static PropertyValue FromVector(const Vector3& value)
        {
            return PropertyValue(Kind::Vector, false, 0.0, value, {});
        }

        static PropertyValue FromText(std::string value)
        {
            return PropertyValue(Kind::Text, false, 0.0, Vector3(0.0f), std::move(value));
        }

        Kind GetKind() const { return m_Kind; }
        bool IsValid() const { return m_Kind != Kind::None; }

        bool AsBool(bool fallback = false) const
        {
            if (m_Kind == Kind::Bool)
                return m_Bool;
            if (m_Kind == Kind::Number)
                return m_Number != 0.0;
            return fallback;
        }

        double AsNumber(double fallback = 0.0) const
        {
            if (m_Kind == Kind::Number)
                return m_Number;
            if (m_Kind == Kind::Bool)
                return m_Bool ? 1.0 : 0.0;
            return fallback;
        }

        float AsFloat(float fallback = 0.0f) const { return static_cast<float>(AsNumber(fallback)); }

        Vector3 AsVector(const Vector3& fallback = Vector3(0.0f)) const
        {
            return m_Kind == Kind::Vector ? m_Vector : fallback;
        }

        const std::string& AsText() const { return m_Text; }

        std::string ToDisplayString() const;

    private:
        PropertyValue(Kind kind, bool boolValue, double numberValue, const Vector3& vectorValue,
            std::string textValue)
            : m_Kind(kind), m_Bool(boolValue), m_Number(numberValue), m_Vector(vectorValue),
              m_Text(std::move(textValue))
        {
        }

        Kind m_Kind = Kind::None;
        bool m_Bool = false;
        double m_Number = 0.0;
        Vector3 m_Vector{0.0f};
        std::string m_Text;
    };

    // Single source of truth for component and property names. The command line,
    // the Lua bindings and (later) the editor inspector all read and write
    // components through this layer, so a field is documented exactly once.
    namespace Properties
    {
        // Canonical lower case type names, in a stable order.
        const std::vector<std::string>& GetComponentTypeNames();

        bool IsComponentType(std::string_view type);

        // "BoxCollider" for "boxcollider".
        std::string GetDisplayName(std::string_view type);

        bool HasComponent(const Scene& scene, Entity entity, std::string_view type);
        bool AddComponent(Scene& scene, Entity entity, std::string_view type, std::string& outError);
        bool RemoveComponent(Scene& scene, Entity entity, std::string_view type, std::string& outError);

        // Canonical property names, in a stable order. Aliases are accepted by
        // Get/SetProperty but are not listed.
        std::vector<std::string> GetPropertyNames(std::string_view type);

        // Values a text property accepts. Editors show these as a combo box, and
        // the accepted spellings match what SetProperty parses.
        std::vector<std::string> GetEnumOptions(std::string_view type, std::string_view property);

        bool GetProperty(const Scene& scene, Entity entity, std::string_view type, std::string_view property,
            PropertyValue& outValue);
        bool SetProperty(Scene& scene, Entity entity, std::string_view type, std::string_view property,
            const PropertyValue& value, std::string& outError);

        // Command line friendly wrappers that parse and format text. Vectors are
        // written as "x,y,z" and body types as their enum name.
        bool GetPropertyAsString(const Scene& scene, Entity entity, std::string_view type, std::string_view property,
            std::string& outValue);
        bool SetPropertyFromString(Scene& scene, Entity entity, std::string_view type, std::string_view property,
            std::string_view text, std::string& outError);
    }
}
