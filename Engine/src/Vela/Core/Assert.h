#pragma once

#include "Vela/Core/Base.h"

#include <cstdio>
#include <cstdlib>

namespace Vela::Detail
{
    // Reports a failed assertion. Never returns when fatal is true.
    void ReportAssertion(const char* expression, const char* message, const char* file, int line, bool fatal);
}

#if defined(_MSC_VER)
    #define VELA_DEBUGBREAK() __debugbreak()
#elif defined(__GNUC__) || defined(__clang__)
    #define VELA_DEBUGBREAK() __builtin_trap()
#else
    #include <csignal>
    #define VELA_DEBUGBREAK() std::raise(SIGTRAP)
#endif

#if VELA_ENABLE_ASSERTS
    #define VELA_CORE_ASSERT(expression, message)                                                                        \
        do                                                                                                               \
        {                                                                                                                \
            if (!(expression))                                                                                           \
                ::Vela::Detail::ReportAssertion(#expression, message, __FILE__, __LINE__, true);                         \
        } while (false)

    #define VELA_CORE_VERIFY(expression)                                                                                 \
        do                                                                                                               \
        {                                                                                                                \
            if (!(expression))                                                                                           \
                ::Vela::Detail::ReportAssertion(#expression, "", __FILE__, __LINE__, true);                              \
        } while (false)

    #define VELA_CORE_VERIFY_MSG(expression, message) VELA_CORE_ASSERT(expression, message)
#else
    #define VELA_CORE_ASSERT(expression, message) ((void)0)
    #define VELA_CORE_VERIFY(expression) ((void)(expression))
    #define VELA_CORE_VERIFY_MSG(expression, message) ((void)(expression))
#endif

#define VELA_ASSERT VELA_CORE_ASSERT
#define VELA_VERIFY VELA_CORE_VERIFY
