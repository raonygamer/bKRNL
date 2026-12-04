#pragma once

#include <functional>
#include <source_location>
#include <string_view>

namespace bkrnl::tests
{
    // Records a failed expectation; the test run fails when any were recorded.
    void check(bool condition, std::string_view expression, std::source_location location = std::source_location::current());

    int failures() noexcept;

    // Registers a test case to run from main.
    struct TestCase
    {
        TestCase(std::string_view name, std::function<void()> body);
    };
}

#define BKRNL_CHECK(condition) ::bkrnl::tests::check(static_cast<bool>(condition), #condition)
