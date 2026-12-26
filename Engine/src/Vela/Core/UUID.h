#pragma once

#include "Vela/Core/Base.h"

namespace Vela
{
    // 64-bit identifier used by scenes and assets. UUID::Generate() returns a
    // non-zero random identifier; the default constructed UUID is the nil id.
    class UUID
    {
    public:
        UUID() = default;
        explicit UUID(uint64_t uuid)
            : m_UUID(uuid)
        {
        }

        static UUID Generate();
        static UUID FromString(std::string_view text);

        bool IsValid() const { return m_UUID != 0; }
        uint64_t Value() const { return m_UUID; }
        std::string ToString() const;

        operator uint64_t() const { return m_UUID; }

        bool operator==(const UUID& other) const = default;
        bool operator!=(const UUID& other) const = default;

    private:
        uint64_t m_UUID = 0;
    };
}

namespace std
{
    template<>
    struct hash<Vela::UUID>
    {
        size_t operator()(const Vela::UUID& uuid) const noexcept
        {
            return std::hash<uint64_t>{}(uuid.Value());
        }
    };
}
