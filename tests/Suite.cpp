#include <bkrnl/tests/Suite.hpp>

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

int bkrnl::tests::Run(int argc, char** argv)
{
    std::string_view only;
    for (int i = 1; i < argc; ++i)
    {
        const std::string_view argument = argv[i];
        if (argument.starts_with("--only="))
        {
            only = argument.substr(7);
        }
        else if (argument == "--based")
        {
            if (auto set = bjit::guest::SetAddressing(bjit::guest::Addressing::Based); !set)
            {
                std::println(stderr, "cannot use based addressing: {}", set.error().Message);
                return 1;
            }
        }
        else
        {
            std::println(stderr, "unknown option {}", argument);
            return 2;
        }
    }
    bool matched = false;
    for (const auto& test : bkrnl::tests::GetRegistry())
    {
        if (!only.empty() && !std::string_view(test.Name).contains(only))
        {
            continue;
        }
        matched = true;
        const int before = bkrnl::tests::GetFailures();
        test.Body();
        std::println("{} {}", bkrnl::tests::GetFailures() == before ? "pass" : "FAIL", test.Name);
    }
    if (!matched)
    {
        std::println(stderr, "No matching tests for {}", only);
        return 2;
    }
    return bkrnl::tests::GetFailures() == 0 ? 0 : 1;
}
