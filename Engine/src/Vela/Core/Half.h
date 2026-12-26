#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace Vela
{
    // IEEE 754 binary16 conversions used for HDR texture uploads and readbacks.
    inline uint16_t FloatToHalf(float value)
    {
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));

        const uint32_t sign = (bits >> 16) & 0x8000u;
        int32_t exponent = static_cast<int32_t>((bits >> 23) & 0xFF) - 127;

        if (exponent > 15)
            return static_cast<uint16_t>(sign | 0x7C00u); // overflow -> infinity

        if (exponent < -24)
            return static_cast<uint16_t>(sign); // underflow -> zero

        if (exponent < -14)
        {
            // Subnormal half.
            const uint32_t mantissa = (bits & 0x7FFFFFu) | 0x800000u;
            const int32_t shift = -exponent - 14;
            return static_cast<uint16_t>(sign | (mantissa >> (13 + shift)));
        }

        const uint32_t mantissa = (bits >> 13) & 0x3FFu;
        return static_cast<uint16_t>(sign | (static_cast<uint32_t>(exponent + 15) << 10) | mantissa);
    }

    inline float HalfToFloat(uint16_t value)
    {
        const uint32_t sign = (value >> 15) & 0x1u;
        const uint32_t exponent = (value >> 10) & 0x1Fu;
        const uint32_t mantissa = value & 0x3FFu;

        uint32_t bits = sign << 31;
        if (exponent == 0)
        {
            if (mantissa == 0)
            {
                float zero = 0.0f;
                std::memcpy(&zero, &bits, sizeof(zero));
                return zero;
            }
            const float result = std::ldexp(static_cast<float>(mantissa), -24);
            return sign ? -result : result;
        }

        if (exponent == 31)
        {
            bits |= 0x7F800000u;
            bits |= mantissa << 13;
            float result = 0.0f;
            std::memcpy(&result, &bits, sizeof(result));
            return result;
        }

        bits |= (exponent + 112) << 23;
        bits |= mantissa << 13;
        float result = 0.0f;
        std::memcpy(&result, &bits, sizeof(result));
        return result;
    }
}
