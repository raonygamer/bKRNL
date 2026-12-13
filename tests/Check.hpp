#pragma once

#include <functional>
#include <source_location>
#include <string_view>

/// bKRNL's tests: test cases that register themselves to run from main, and the checks
/// they make.
namespace bkrnl::tests
{
    /// Records a failed expectation, and prints where it failed; the test run fails when any
    /// were recorded.
    ///
    /// @param condition Whether the expectation holds.
    /// @param expression The expectation as written, for the message.
    /// @param location Where it is checked.
    /// @see BKRNL_CHECK
    void Check(bool condition, std::string_view expression, std::source_location location = std::source_location::current());

    /// @return The failed expectations recorded so far.
    int GetFailures() noexcept;

    /// Registers a test case to run from main; each test is a TestCase at namespace scope.
    struct TestCase
    {
        /// Registers a test case.
        ///
        /// @param name What it shows, printed with its result.
        /// @param body Runs it, checking its expectations with BKRNL_CHECK.
        TestCase(std::string_view name, std::function<void()> body);
    };
}

/// Checks an expectation, recording it as failed where @p condition is false.
///
/// @param condition The expectation, also printed as written where it fails.
#define BKRNL_CHECK(condition) ::bkrnl::tests::Check(static_cast<bool>(condition), #condition)
