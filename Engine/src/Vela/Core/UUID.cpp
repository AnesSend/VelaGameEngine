#include "VelaPch.h"

#include "Vela/Core/UUID.h"

#include <random>

namespace Vela
{
    namespace
    {
        std::mt19937_64& GetGenerator()
        {
            static std::mt19937_64 generator = []
            {
                std::random_device device;
                std::seed_seq seed{device(), device(), device(), device()};
                return std::mt19937_64(seed);
            }();
            return generator;
        }
    }

    UUID UUID::Generate()
    {
        static std::mutex mutex;
        std::lock_guard lock(mutex);

        std::uniform_int_distribution<uint64_t> distribution(1, std::numeric_limits<uint64_t>::max());
        return UUID(distribution(GetGenerator()));
    }

    UUID UUID::FromString(std::string_view text)
    {
        if (text.empty())
            return UUID();

        std::string copy(text);
        if (copy.starts_with("0x") || copy.starts_with("0X"))
            copy.erase(0, 2);

        try
        {
            size_t consumed = 0;
            const uint64_t value = std::stoull(copy, &consumed, 16);
            if (consumed != copy.size())
                return UUID();
            return UUID(value);
        }
        catch (...)
        {
            return UUID();
        }
    }

    std::string UUID::ToString() const
    {
        char buffer[17];
        std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(m_UUID));
        return std::string(buffer);
    }
}
