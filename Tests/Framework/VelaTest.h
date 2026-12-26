#pragma once

// Minimal test framework used by the Vela test suite. It intentionally has no
// external dependencies so tests can run anywhere the engine builds.

#include "Vela/Core/Log.h"

#include <cmath>
#include <cstdio>
#include <exception>
#include <functional>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace Vela::Test
{
    struct TestCase
    {
        const char* Suite;
        const char* Name;
        void (*Function)();
    };

    struct AbortTest final : std::exception
    {
        const char* what() const noexcept override { return "test aborted"; }
    };

    struct TestResult
    {
        std::string Suite;
        std::string Name;
        bool Passed = true;
        double DurationMilliseconds = 0.0;
        std::vector<std::string> Failures;
    };

    class Registry
    {
    public:
        static Registry& Get()
        {
            static Registry registry;
            return registry;
        }

        void Add(const TestCase& testCase) { m_Tests.push_back(testCase); }

        const std::vector<TestCase>& GetTests() const { return m_Tests; }

    private:
        std::vector<TestCase> m_Tests;
    };

    class Registrar
    {
    public:
        Registrar(const char* suite, const char* name, void (*function)())
        {
            Registry::Get().Add({suite, name, function});
        }
    };

    struct RunOptions
    {
        std::vector<std::string> Filters;
        bool ListOnly = false;
        bool Verbose = false;
        std::string XmlOutputPath;
    };

    namespace Detail
    {
        inline std::vector<std::string>& ActiveFailures()
        {
            static thread_local std::vector<std::string> failures;
            return failures;
        }

        inline void Fail(const char* file, int line, const std::string& message)
        {
            std::ostringstream stream;
            stream << file << ':' << line << ": " << message;
            ActiveFailures().push_back(stream.str());
        }

        template<typename T>
        std::string FormatValue(const T& value)
        {
            if constexpr (std::is_same_v<T, bool>)
            {
                return value ? "true" : "false";
            }
            else if constexpr (std::is_enum_v<T>)
            {
                return std::to_string(static_cast<long long>(value));
            }
            else if constexpr (std::is_arithmetic_v<T>)
            {
                std::ostringstream stream;
                stream.precision(9);
                stream << value;
                return stream.str();
            }
            else if constexpr (std::is_convertible_v<T, std::string_view>)
            {
                return std::string(std::string_view(value));
            }
            else
            {
                return "<value>";
            }
        }

        template<typename A, typename B>
        void ExpectEquals(const A& actual, const B& expected, const char* expression, const char* file, int line)
        {
            if (!(actual == expected))
            {
                Fail(file, line, std::string(expression) + " (actual: " + FormatValue(actual) + ", expected: " +
                    FormatValue(expected) + ")");
            }
        }

        template<typename A, typename B>
        void RequireEquals(const A& actual, const B& expected, const char* expression, const char* file, int line)
        {
            if (!(actual == expected))
            {
                Fail(file, line, std::string(expression) + " (actual: " + FormatValue(actual) + ", expected: " +
                    FormatValue(expected) + ")");
                throw AbortTest();
            }
        }

        int RunAll(const RunOptions& options);
    }

    // Captures engine log output for assertions. Restores the previous sink set on destruction.
    class LogCapture
    {
    public:
        LogCapture()
        {
            Log::AddSink([this](LogLevel level, std::string_view message)
            {
                m_Messages.emplace_back(message);
                m_Levels.push_back(level);
            });
        }

        ~LogCapture() { Log::ClearSinks(); }

        const std::vector<std::string>& GetMessages() const { return m_Messages; }
        const std::vector<LogLevel>& GetLevels() const { return m_Levels; }

        bool Contains(std::string_view needle) const
        {
            for (const std::string& message : m_Messages)
            {
                if (message.find(needle) != std::string::npos)
                    return true;
            }
            return false;
        }

        void Clear()
        {
            m_Messages.clear();
            m_Levels.clear();
        }

    private:
        std::vector<std::string> m_Messages;
        std::vector<LogLevel> m_Levels;
    };
}

#define VELA_TEST(suite, name)                                                                                          \
    static void VelaTest_##suite##_##name();                                                                            \
    static const ::Vela::Test::Registrar VelaTestRegistrar_##suite##_##name(#suite, #name, &VelaTest_##suite##_##name); \
    static void VelaTest_##suite##_##name()

#define VELA_EXPECT_TRUE(expression)                                                                                    \
    do                                                                                                                  \
    {                                                                                                                   \
        if (!(expression))                                                                                              \
            ::Vela::Test::Detail::Fail(__FILE__, __LINE__, "expected true: " #expression);                              \
    } while (false)

#define VELA_EXPECT_FALSE(expression)                                                                                   \
    do                                                                                                                  \
    {                                                                                                                   \
        if ((expression))                                                                                               \
            ::Vela::Test::Detail::Fail(__FILE__, __LINE__, "expected false: " #expression);                             \
    } while (false)

#define VELA_EXPECT_EQ(actual, expected) ::Vela::Test::Detail::ExpectEquals((actual), (expected), #actual " == " #expected, __FILE__, __LINE__)

#define VELA_EXPECT_NE(actual, expected)                                                                                \
    do                                                                                                                  \
    {                                                                                                                   \
        if ((actual) == (expected))                                                                                     \
            ::Vela::Test::Detail::Fail(__FILE__, __LINE__, #actual " != " #expected);                                   \
    } while (false)

#define VELA_REQUIRE_EQ(actual, expected) ::Vela::Test::Detail::RequireEquals((actual), (expected), #actual " == " #expected, __FILE__, __LINE__)

#define VELA_EXPECT_NEAR(actual, expected, tolerance)                                                                   \
    do                                                                                                                  \
    {                                                                                                                   \
        const auto velaTestActualValue = (actual);                                                                       \
        const auto velaTestExpectedValue = (expected);                                                                   \
        const auto velaTestTolerance = (tolerance);                                                                      \
        if (!(std::abs(static_cast<double>(velaTestActualValue) - static_cast<double>(velaTestExpectedValue)) <=          \
                static_cast<double>(velaTestTolerance)))                                                                 \
            ::Vela::Test::Detail::Fail(__FILE__, __LINE__,                                                              \
                std::string(#actual " ~= " #expected " (actual: ") +                                                \
                    ::Vela::Test::Detail::FormatValue(velaTestActualValue) + ", expected: " +                         \
                    ::Vela::Test::Detail::FormatValue(velaTestExpectedValue) + ")");                                  \
    } while (false)

#define VELA_REQUIRE(expression)                                                                                        \
    do                                                                                                                  \
    {                                                                                                                   \
        if (!(expression))                                                                                              \
        {                                                                                                               \
            ::Vela::Test::Detail::Fail(__FILE__, __LINE__, "required: " #expression);                                   \
            throw ::Vela::Test::AbortTest();                                                                            \
        }                                                                                                               \
    } while (false)

#define VELA_EXPECT_THROW(expression, exceptionType)                                                                    \
    do                                                                                                                  \
    {                                                                                                                   \
        bool velaTestThrewExpected = false;                                                                             \
        try                                                                                                             \
        {                                                                                                               \
            expression;                                                                                                 \
        }                                                                                                               \
        catch (const exceptionType&)                                                                                    \
        {                                                                                                               \
            velaTestThrewExpected = true;                                                                               \
        }                                                                                                               \
        catch (...)                                                                                                     \
        {                                                                                                               \
        }                                                                                                               \
        if (!velaTestThrewExpected)                                                                                     \
            ::Vela::Test::Detail::Fail(__FILE__, __LINE__, "expected " #expression " to throw " #exceptionType);        \
    } while (false)

#define VELA_EXPECT_NO_THROW(expression)                                                                                \
    do                                                                                                                  \
    {                                                                                                                   \
        try                                                                                                             \
        {                                                                                                               \
            expression;                                                                                                 \
        }                                                                                                               \
        catch (const std::exception& velaTestException)                                                                 \
        {                                                                                                               \
            ::Vela::Test::Detail::Fail(__FILE__, __LINE__,                                                              \
                std::string("unexpected exception: ") + velaTestException.what());                                      \
        }                                                                                                               \
    } while (false)

#define VELA_EXPECT_STREQ(actual, expected)                                                                             \
    ::Vela::Test::Detail::ExpectEquals(std::string(actual), std::string(expected), #actual " == " #expected, __FILE__, __LINE__)
