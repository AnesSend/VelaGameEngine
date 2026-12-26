#pragma once

#include "Vela/Core/Base.h"

namespace Vela
{
    // Wall-clock timestep wrapper. The application layer smooths it so gameplay
    // code sees stable values even when a frame takes unusually long.
    class Timestep
    {
    public:
        Timestep(float seconds = 0.0f)
            : m_Seconds(seconds)
        {
        }

        float GetSeconds() const { return m_Seconds; }
        float GetMilliseconds() const { return m_Seconds * 1000.0f; }

        operator float() const { return m_Seconds; }

    private:
        float m_Seconds;
    };

    // Monotonic stopwatch used by the runtime frame loop.
    class Stopwatch
    {
    public:
        Stopwatch()
            : m_Start(std::chrono::steady_clock::now()), m_Last(m_Start)
        {
        }

        void Reset()
        {
            m_Start = std::chrono::steady_clock::now();
            m_Last = m_Start;
        }

        // Seconds elapsed since the previous call to Tick().
        float Tick()
        {
            const auto now = std::chrono::steady_clock::now();
            const std::chrono::duration<float> delta = now - m_Last;
            m_Last = now;
            return delta.count();
        }

        float GetTotalSeconds() const
        {
            const std::chrono::duration<float> total = std::chrono::steady_clock::now() - m_Start;
            return total.count();
        }

    private:
        std::chrono::steady_clock::time_point m_Start;
        std::chrono::steady_clock::time_point m_Last;
    };
}
