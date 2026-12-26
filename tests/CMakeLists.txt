add_library(bKRNLTestSuite OBJECT
    DiscImageTest.cpp
    KernelTest.cpp
    Suite.cpp
    TitleImage.cpp
    UnitTest.cpp
)
add_library(bKRNL::TestSuite ALIAS bKRNLTestSuite)
target_include_directories(bKRNLTestSuite PUBLIC include)
target_compile_features(bKRNLTestSuite PRIVATE cxx_std_23)
# Unit tests reach the kernel's internal components directly.
target_include_directories(bKRNLTestSuite PRIVATE ../bKRNL/src)
target_link_libraries(bKRNLTestSuite PRIVATE bKRNL::bKRNL)
set_target_properties(bKRNLTestSuite PROPERTIES CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON FOLDER Tests)
if(MSVC)
    target_compile_options(bKRNLTestSuite PRIVATE /W4 /permissive-)
else()
    target_compile_options(bKRNLTestSuite PRIVATE -Wall -Wextra -Wpedantic -Werror=shadow)
endif()

if(BKRNL_BUILD_TESTS)
    add_executable(bKRNLTests Main.cpp)
    target_compile_features(bKRNLTests PRIVATE cxx_std_23)
    target_link_libraries(bKRNLTests PRIVATE bKRNL::TestSuite)
    set_target_properties(bKRNLTests PROPERTIES CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON FOLDER Tests
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests" BUILD_RPATH_USE_ORIGIN ON)
    if(WIN32 AND TARGET bJITShared)
        add_custom_command(TARGET bKRNLTests POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:bKRNLTests> $<TARGET_FILE_DIR:bKRNLTests>
            COMMAND_EXPAND_LISTS VERBATIM)
    endif()
    add_test(NAME unit COMMAND bKRNLTests)
    add_test(NAME unit-based COMMAND bKRNLTests --based)
endif()
