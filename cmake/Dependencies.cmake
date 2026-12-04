# bKRNL builds on bJIT. An embedder that already has bJIT, such as Blackout, adds it first and
# bKRNL uses that one, so that the kernel and the embedder share one recompiler. Built on its
# own, bKRNL uses its bJIT submodule.
if(NOT TARGET bJIT::bJIT)
    if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/../vendor/bJIT/CMakeLists.txt")
        message(FATAL_ERROR "bJIT is missing: run git submodule update --init --recursive")
    endif()
    set(BJIT_BUILD_SHARED ${BKRNL_BUILD_SHARED} CACHE BOOL "" FORCE)
    set(BJIT_BUILD_RUNNER OFF CACHE BOOL "" FORCE)
    set(BJIT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../vendor/bJIT" "${CMAKE_BINARY_DIR}/vendor/bJIT" EXCLUDE_FROM_ALL SYSTEM)
endif()
if(BKRNL_BUILD_SHARED AND NOT TARGET bJIT::Shared)
    message(FATAL_ERROR "the shared bKRNL needs the shared bJIT: enable BJIT_BUILD_SHARED")
endif()
