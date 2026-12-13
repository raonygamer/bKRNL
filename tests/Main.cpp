#include "Check.hpp"

#include <bjit/guest/Memory.hpp>

#include <cstdio>
#include <print>
#include <string>
#include <vector>

namespace bkrnl::tests
{
    namespace
    {
        /// A test case TestCase registered.
        struct Registered
        {
            std::string Name;           ///< What it shows.
            std::function<void()> Body; ///< Runs it.
        };

        /// @return The test cases registered, in the order they were; made on first use, so
        ///         that test cases at namespace scope in any file can register.
        std::vector<Registered>& GetRegistry()
        {
            static std::vector<Registered> Registry;
            return Registry;
        }

        int Failures = 0; ///< The failed expectations recorded.
    }

    int GetFailures() noexcept
    {
        return Failures;
    }

    void Check(bool condition, std::string_view expression, std::source_location location)
    {
        if (!condition)
        {
            Failures++;
            std::println(stderr, "{}:{}: check failed: {}", location.file_name(), location.line(), expression);
        }
    }

    TestCase::TestCase(std::string_view name, std::function<void()> body)
    {
        GetRegistry().push_back({ std::string(name), std::move(body) });
    }
}

/// Runs every test case and prints each one's result.
///
/// @param argc The arguments' count.
/// @param argv The arguments: --based runs every test with bJIT's based title addressing.
/// @return 0 where every check passed, else 1.
int main(int argc, char** argv)
{
    if (argc > 1 && std::string_view(argv[1]) == "--based")
    {
        if (auto set = bjit::guest::SetAddressing(bjit::guest::Addressing::Based); !set)
        {
            std::println(stderr, "cannot use based addressing: {}", set.error().Message);
            return 1;
        }
    }
    for (const auto& test : bkrnl::tests::GetRegistry())
    {
        const int before = bkrnl::tests::GetFailures();
        test.Body();
        std::println("{} {}", bkrnl::tests::GetFailures() == before ? "pass" : "FAIL", test.Name);
    }
    return bkrnl::tests::GetFailures() == 0 ? 0 : 1;
}
