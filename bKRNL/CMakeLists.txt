cmake_minimum_required(VERSION 3.25)
project(bKRNL VERSION 0.1.0 LANGUAGES C CXX)

option(BKRNL_BUILD_SHARED "Also build bKRNL as a .so or .dll" ${PROJECT_IS_TOP_LEVEL})
# The threads, memory, files and sections categories cost a check in exports titles call
# often, so release builds leave them out. The title's debug output and the kernel's
# diagnostics are always built.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(BKRNL_LOGGING_DEFAULT ON)
else()
    set(BKRNL_LOGGING_DEFAULT OFF)
endif()
option(BKRNL_LOGGING "Build the log's threads, memory, files and sections categories in" ${BKRNL_LOGGING_DEFAULT})

include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/Dependencies.cmake")

set(BKRNL_SOURCES
    src/ExportNames.cpp
    src/Kernel.cpp
    src/crypto/CryptoExports.cpp
    src/crypto/SHA1.cpp
    src/dispatch/DPCQueue.cpp
    src/dispatch/Dispatcher.cpp
    src/dispatch/DispatcherExports.cpp
    src/dispatch/TimerQueue.cpp
    src/exports/ExportTable.cpp
    src/hal/HalExports.cpp
    src/image/SectionExports.cpp
    src/io/DiscImage.cpp
    src/io/DiscVolume.cpp
    src/io/FileObject.cpp
    src/io/HostVolume.cpp
    src/io/IOExports.cpp
    src/io/IOQueue.cpp
    src/io/ObjectNamespace.cpp
    src/io/XDVDFS.cpp
    src/memory/ContiguousMemory.cpp
    src/memory/KernelData.cpp
    src/memory/MemoryManager.cpp
    src/memory/MemoryRegion.cpp
    src/memory/PageAllocator.cpp
    src/memory/Pool.cpp
    src/memory/VirtualMemory.cpp
    src/objects/HandleTable.cpp
    src/objects/ObjectManager.cpp
    src/rtl/DOSErrors.cpp
    src/rtl/ExceptionDispatcher.cpp
    src/rtl/Format.cpp
    src/rtl/RtlExports.cpp
    src/rtl/TimeFields.cpp
    src/threads/KernelThread.cpp
    src/threads/ThreadManager.cpp
)

# The host backend, one implementation per platform.
if(WIN32)
    list(APPEND BKRNL_SOURCES src/host/windows/HostFile.cpp src/host/windows/ThreadName.cpp)
else()
    list(APPEND BKRNL_SOURCES src/host/posix/HostFile.cpp src/host/posix/ThreadName.cpp)
endif()

# The static and shared libraries compile separately because their export decoration differs.
function(bkrnl_configure_library target bjit_target)
    target_sources(${target}
        PRIVATE ${BKRNL_SOURCES}
        PUBLIC FILE_SET HEADERS BASE_DIRS include FILES
            include/bkrnl/DiscImage.hpp
            include/bkrnl/Export.hpp
            include/bkrnl/Kernel.hpp
            include/bkrnl/Log.hpp
    )
    target_compile_features(${target} PUBLIC cxx_std_23)
    target_include_directories(${target} PRIVATE src)
    target_compile_definitions(${target} PRIVATE BKRNL_VERSION="${PROJECT_VERSION}" BKRNL_LOGGING=$<BOOL:${BKRNL_LOGGING}>)
    # The kernel and its embedder must share one bJIT.
    target_link_libraries(${target} PUBLIC ${bjit_target})
    set_target_properties(${target} PROPERTIES
        CXX_EXTENSIONS OFF
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        POSITION_INDEPENDENT_CODE ON
        FOLDER bKRNL
    )
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        # The kernel's code leaves the x87 alone (see ExportTable.cpp): GCC computes some
        # float and double functions there unless told not to.
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            target_compile_options(${target} PRIVATE -mno-fancy-math-387)
        endif()
    endif()
endfunction()

# Binaries are named bKRNL.dll on Windows and libbKRNL.so on Linux, without a version, as they
# ship beside their embedder.
add_library(bKRNL STATIC)
add_library(bKRNL::bKRNL ALIAS bKRNL)
bkrnl_configure_library(bKRNL bJIT::bJIT)
target_compile_definitions(bKRNL PUBLIC BKRNL_STATIC)
if(WIN32)
    # bKRNL.lib is the import library of bKRNL.dll.
    set_target_properties(bKRNL PROPERTIES OUTPUT_NAME bKRNLStatic)
else()
    set_target_properties(bKRNL PROPERTIES OUTPUT_NAME bKRNL)
endif()

if(BKRNL_BUILD_SHARED)
    add_library(bKRNLShared SHARED)
    add_library(bKRNL::Shared ALIAS bKRNLShared)
    bkrnl_configure_library(bKRNLShared bJIT::Shared)
    target_compile_definitions(bKRNLShared PRIVATE BKRNL_BUILDING)
    set_target_properties(bKRNLShared PROPERTIES
        OUTPUT_NAME bKRNL
    )
    if(UNIX AND NOT APPLE)
        target_link_options(bKRNLShared PRIVATE "LINKER:--no-undefined")
    endif()
endif()

# Its functions are declared to leave the x87 alone: see ExportTable.cpp.
if(BKRNL_BUILD_SHARED)
    bjit_check_x87(bKRNLShared)
else()
    bjit_check_x87(bKRNL)
endif()
