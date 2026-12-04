#include <bkrnl/Kernel.hpp>

#include <cstdlib>
#include <print>

int main()
{
    int failures = 0;
    const auto check = [&](bool condition, const char* expression)
    {
        if (!condition)
        {
            failures++;
            std::println(stderr, "check failed: {}", expression);
        }
    };
    check(bkrnl::exportName(255) == "PsCreateSystemThreadEx", "ordinal 255 is PsCreateSystemThreadEx");
    check(bkrnl::exportName(187) == "NtClose", "ordinal 187 is NtClose");
    check(bkrnl::exportName(0).empty(), "ordinal 0 has no name");
    check(bkrnl::exportName(1000).empty(), "ordinals past the table have no name");

    bjit::Recompiler recompiler;
    auto kernel = bkrnl::Kernel::attach(recompiler);
    check(!kernel && kernel.error().Code == bjit::ErrorCode::NotLoaded, "attaching needs a loaded image");
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
