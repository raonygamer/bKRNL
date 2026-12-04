# Fails the test run on unformatted sources. Exclude with: ctest -LE format
find_program(BKRNL_BASH NAMES bash)
if(BKRNL_BASH)
    add_test(NAME format COMMAND "${BKRNL_BASH}" tools/format.sh --check WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    set_tests_properties(format PROPERTIES LABELS format)
endif()
