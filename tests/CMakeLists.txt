add_executable(bKRNLTests
    DiscImageTest.cpp
    KernelTest.cpp
    Main.cpp
    TitleImage.cpp
    UnitTest.cpp
)
target_compile_features(bKRNLTests PRIVATE cxx_std_23)
# Unit tests reach the kernel's internal components directly.
target_include_directories(bKRNLTests PRIVATE ../bKRNL/src)
target_link_libraries(bKRNLTests PRIVATE bKRNL::bKRNL)
set_target_properties(bKRNLTests PROPERTIES CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON FOLDER Tests)
if(MSVC)
    target_compile_options(bKRNLTests PRIVATE /W4 /permissive-)
else()
    target_compile_options(bKRNLTests PRIVATE -Wall -Wextra -Wpedantic -Werror=shadow)
endif()
add_test(NAME unit COMMAND bKRNLTests)
add_test(NAME unit-based COMMAND bKRNLTests --based)
