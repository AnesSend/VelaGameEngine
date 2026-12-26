#pragma once

#include "Vela/Math/Math.h"

#include <nlohmann/json.hpp>

namespace Vela
{
    using json = nlohmann::json;

    namespace Json
    {
        // Parses JSON text. Returns false and fills outError on failure.
        inline bool Parse(std::string_view text, json& outValue, std::string* outError = nullptr)
        {
            try
            {
                outValue = json::parse(text.begin(), text.end());
                return true;
            }
            catch (const std::exception& exception)
            {
                if (outError)
                    *outError = exception.what();
                return false;
            }
        }

        inline std::string Serialize(const json& value, int indent = 2)
        {
            return value.dump(indent);
        }

        inline Vector3 ReadVector3(const json& value, const char* key, const Vector3& fallback = Vector3(0.0f))
        {
            const auto iterator = value.find(key);
            if (iterator == value.end() || !iterator->is_array() || iterator->size() < 3)
                return fallback;

            return Vector3((*iterator)[0].get<float>(), (*iterator)[1].get<float>(), (*iterator)[2].get<float>());
        }

        inline Vector4 ReadVector4(const json& value, const char* key, const Vector4& fallback = Vector4(0.0f))
        {
            const auto iterator = value.find(key);
            if (iterator == value.end() || !iterator->is_array() || iterator->size() < 4)
                return fallback;

            return Vector4((*iterator)[0].get<float>(), (*iterator)[1].get<float>(), (*iterator)[2].get<float>(),
                (*iterator)[3].get<float>());
        }

        inline void WriteVector3(json& value, const char* key, const Vector3& vector)
        {
            value[key] = json::array({vector.x, vector.y, vector.z});
        }

        inline void WriteVector4(json& value, const char* key, const Vector4& vector)
        {
            value[key] = json::array({vector.x, vector.y, vector.z, vector.w});
        }
    }
}
