#include "VelaTest.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace Vela::Test::Detail
{
    namespace
    {
        bool MatchesFilter(const TestCase& testCase, const std::vector<std::string>& filters)
        {
            if (filters.empty())
                return true;

            const std::string fullName = std::string(testCase.Suite) + "." + testCase.Name;
            return std::any_of(filters.begin(), filters.end(), [&fullName](const std::string& filter)
            {
                return fullName.find(filter) != std::string::npos;
            });
        }

        std::string XmlEscape(std::string_view text)
        {
            std::string escaped;
            escaped.reserve(text.size());
            for (const char character : text)
            {
                switch (character)
                {
                    case '&': escaped += "&amp;"; break;
                    case '<': escaped += "&lt;"; break;
                    case '>': escaped += "&gt;"; break;
                    case '"': escaped += "&quot;"; break;
                    case '\'': escaped += "&apos;"; break;
                    default: escaped += character; break;
                }
            }
            return escaped;
        }

        void WriteXml(const std::string& path, const std::vector<TestResult>& results, double totalSeconds)
        {
            std::ofstream stream(path, std::ios::out | std::ios::trunc);
            if (!stream.is_open())
                return;

            size_t failures = 0;
            for (const TestResult& result : results)
            {
                if (!result.Passed)
                    ++failures;
            }

            stream << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
            stream << "<testsuites name=\"Vela\" tests=\"" << results.size() << "\" failures=\"" << failures
                   << "\" time=\"" << totalSeconds << "\">\n";

            std::string currentSuite;
            for (const TestResult& result : results)
            {
                if (result.Suite != currentSuite)
                {
                    if (!currentSuite.empty())
                        stream << "  </testsuite>\n";
                    currentSuite = result.Suite;
                    stream << "  <testsuite name=\"" << XmlEscape(currentSuite) << "\">\n";
                }

                stream << "    <testcase classname=\"" << XmlEscape(result.Suite) << "\" name=\""
                       << XmlEscape(result.Name) << "\" time=\"" << result.DurationMilliseconds / 1000.0 << "\"";
                if (result.Passed)
                {
                    stream << "/>\n";
                }
                else
                {
                    stream << ">\n";
                    for (const std::string& failure : result.Failures)
                        stream << "      <failure message=\"" << XmlEscape(failure) << "\"/>\n";
                    stream << "    </testcase>\n";
                }
            }

            if (!currentSuite.empty())
                stream << "  </testsuite>\n";
            stream << "</testsuites>\n";
        }
    }

    int RunAll(const RunOptions& options)
    {
        std::vector<TestCase> tests;
        for (const TestCase& testCase : Registry::Get().GetTests())
        {
            if (MatchesFilter(testCase, options.Filters))
                tests.push_back(testCase);
        }

        std::stable_sort(tests.begin(), tests.end(), [](const TestCase& a, const TestCase& b)
        {
            const int suiteComparison = std::string_view(a.Suite).compare(b.Suite);
            if (suiteComparison != 0)
                return suiteComparison < 0;
            return std::string_view(a.Name).compare(b.Name) < 0;
        });

        if (options.ListOnly)
        {
            for (const TestCase& testCase : tests)
                std::printf("%s.%s\n", testCase.Suite, testCase.Name);
            return 0;
        }

        std::printf("Running %zu test(s)\n", tests.size());

        std::vector<TestResult> results;
        results.reserve(tests.size());

        const auto startTime = std::chrono::steady_clock::now();
        size_t passed = 0;

        for (const TestCase& testCase : tests)
        {
            TestResult result;
            result.Suite = testCase.Suite;
            result.Name = testCase.Name;

            ActiveFailures().clear();

            const auto testStart = std::chrono::steady_clock::now();
            try
            {
                testCase.Function();
            }
            catch (const AbortTest&)
            {
                // Requirements already recorded the failure.
            }
            catch (const std::exception& exception)
            {
                Fail("<unknown>", 0, std::string("unhandled exception: ") + exception.what());
            }
            catch (...)
            {
                Fail("<unknown>", 0, "unhandled non-standard exception");
            }
            const auto testEnd = std::chrono::steady_clock::now();

            result.DurationMilliseconds = std::chrono::duration<double, std::milli>(testEnd - testStart).count();
            result.Failures = ActiveFailures();
            result.Passed = result.Failures.empty();

            if (result.Passed)
            {
                ++passed;
                if (options.Verbose)
                    std::printf("  [PASS] %s.%s (%.1f ms)\n", testCase.Suite, testCase.Name, result.DurationMilliseconds);
            }
            else
            {
                std::printf("  [FAIL] %s.%s (%.1f ms)\n", testCase.Suite, testCase.Name, result.DurationMilliseconds);
                for (const std::string& failure : result.Failures)
                    std::printf("         %s\n", failure.c_str());
            }

            results.push_back(std::move(result));
        }

        const auto endTime = std::chrono::steady_clock::now();
        const double totalSeconds = std::chrono::duration<double>(endTime - startTime).count();

        if (!options.XmlOutputPath.empty())
            WriteXml(options.XmlOutputPath, results, totalSeconds);

        const size_t failed = tests.size() - passed;
        std::printf("\n%zu passed, %zu failed, %.2f s total\n", passed, failed, totalSeconds);

        return failed == 0 ? 0 : 1;
    }
}
