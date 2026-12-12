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
        struct Registered
        {
            std::string Name;
            std::function<void()> Body;
        };

        std::vector<Registered>& registry()
        {
            static std::vector<Registered> s_Registry;
            return s_Registry;
        }

        int s_Failures = 0;
    }

    int failures() noexcept
    {
        return s_Failures;
    }

    void check(bool condition, std::string_view expression, std::source_location location)
    {
        if (!condition)
        {
            s_Failures++;
            std::println(stderr, "{}:{}: check failed: {}", location.file_name(), location.line(), expression);
        }
    }

    TestCase::TestCase(std::string_view name, std::function<void()> body)
    {
        registry().push_back({ std::string(name), std::move(body) });
    }
}

// --based runs every test with bJIT's based title addressing.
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
    for (const auto& test : bkrnl::tests::registry())
    {
        const int before = bkrnl::tests::failures();
        test.Body();
        std::println("{} {}", bkrnl::tests::failures() == before ? "pass" : "FAIL", test.Name);
    }
    return bkrnl::tests::failures() == 0 ? 0 : 1;
}
