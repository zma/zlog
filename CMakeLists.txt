cmake_minimum_required(VERSION 3.14)

project(zlog
    VERSION 1.1.0
    LANGUAGES C
    DESCRIPTION "A lightweight, low-latency in-memory C logging library"
)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(ZLOG_IS_TOP_LEVEL OFF)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(ZLOG_IS_TOP_LEVEL ON)
endif()

option(ZLOG_BUILD_EXAMPLES "Build the zlog example executable" ${ZLOG_IS_TOP_LEVEL})
option(ZLOG_BUILD_TESTS "Build the zlog unit test suite" ${ZLOG_IS_TOP_LEVEL})
option(ZLOG_BUILD_BENCHMARKS "Build the zlog performance benchmark executable" ${ZLOG_IS_TOP_LEVEL})
option(ZLOG_INSTALL "Generate CMake install targets for zlog" ${ZLOG_IS_TOP_LEVEL})
option(ZLOG_ENABLE_DEBUG "Enable DEBUG log messages (defines DEBUG)" OFF)
option(ZLOG_DISABLE_LOG "Compile out all logging calls and buffer allocation (defines ZLOG_DISABLE_LOG)" OFF)
option(ZLOG_FORCE_FLUSH_BUFFER "Flush buffer on every log call (defines ZLOG_FORCE_FLUSH_BUFFER)" OFF)

set(ZLOG_BUFFER_SIZE "" CACHE STRING "Override default ZLOG_BUFFER_SIZE entry count")
set(ZLOG_BUFFER_STR_MAX_LEN "" CACHE STRING "Override default ZLOG_BUFFER_STR_MAX_LEN byte length")
set(ZLOG_FLUSH_INTERVAL_SEC "" CACHE STRING "Override default ZLOG_FLUSH_INTERVAL_SEC seconds")

find_package(Threads REQUIRED)

add_library(zlog zlog.c)
add_library(zlog::zlog ALIAS zlog)

target_compile_features(zlog PUBLIC c_std_99)
target_link_libraries(zlog PUBLIC Threads::Threads)

target_include_directories(zlog
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

set_target_properties(zlog PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    PUBLIC_HEADER "zlog.h;zlog-config.h"
)

# Keep build configuration defines PRIVATE so consumer translation units
# are not polluted with DEBUG or internal zlog macros.
if(ZLOG_ENABLE_DEBUG)
    target_compile_definitions(zlog PRIVATE DEBUG)
endif()

if(ZLOG_DISABLE_LOG)
    target_compile_definitions(zlog PRIVATE ZLOG_DISABLE_LOG=1)
endif()

if(ZLOG_FORCE_FLUSH_BUFFER)
    target_compile_definitions(zlog PRIVATE ZLOG_FORCE_FLUSH_BUFFER=1)
endif()

if(NOT "${ZLOG_BUFFER_SIZE}" STREQUAL "")
    target_compile_definitions(zlog PRIVATE "ZLOG_BUFFER_SIZE=${ZLOG_BUFFER_SIZE}")
endif()

if(NOT "${ZLOG_BUFFER_STR_MAX_LEN}" STREQUAL "")
    target_compile_definitions(zlog PRIVATE "ZLOG_BUFFER_STR_MAX_LEN=${ZLOG_BUFFER_STR_MAX_LEN}")
endif()

if(NOT "${ZLOG_FLUSH_INTERVAL_SEC}" STREQUAL "")
    target_compile_definitions(zlog PRIVATE "ZLOG_FLUSH_INTERVAL_SEC=${ZLOG_FLUSH_INTERVAL_SEC}")
endif()

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(zlog PRIVATE -Wall -Wextra -Wpedantic -Wformat=2 -Wshadow -Wcast-qual)
endif()

if(ZLOG_BUILD_EXAMPLES)
    add_executable(zlog_example example.c)
    target_link_libraries(zlog_example PRIVATE zlog::zlog)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(zlog_example PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(ZLOG_BUILD_BENCHMARKS)
    add_executable(zlog_bench benchmarks/bench_zlog.c)
    target_link_libraries(zlog_bench PRIVATE zlog::zlog)
    target_compile_features(zlog_bench PRIVATE c_std_99)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(zlog_bench PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
endif()

if(ZLOG_BUILD_TESTS)
    enable_testing()

    # Dedicated INFO-mode test (independent of top-level ZLOG_ENABLE_DEBUG / ZLOG_DISABLE_LOG)
    add_executable(test_zlog tests/test_zlog.c zlog.c)
    target_include_directories(test_zlog PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(test_zlog PRIVATE Threads::Threads)
    target_compile_features(test_zlog PRIVATE c_std_99)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(test_zlog PRIVATE -Wall -Wextra -Wpedantic -Wformat=2)
    endif()
    add_test(NAME zlog_core COMMAND test_zlog)

    # Dedicated DEBUG + small-buffer wrap test
    add_executable(test_zlog_debug tests/test_zlog.c zlog.c)
    target_include_directories(test_zlog_debug PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(test_zlog_debug PRIVATE Threads::Threads)
    target_compile_features(test_zlog_debug PRIVATE c_std_99)
    target_compile_definitions(test_zlog_debug PRIVATE DEBUG ZLOG_BUFFER_SIZE=16)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(test_zlog_debug PRIVATE -Wall -Wextra -Wpedantic -Wformat=2)
    endif()
    add_test(NAME zlog_debug_small_buffer COMMAND test_zlog_debug)

    # Dedicated ZLOG_DISABLE_LOG=1 test
    add_executable(test_zlog_disabled tests/test_zlog_disabled.c zlog.c)
    target_include_directories(test_zlog_disabled PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(test_zlog_disabled PRIVATE Threads::Threads)
    target_compile_features(test_zlog_disabled PRIVATE c_std_99)
    target_compile_definitions(test_zlog_disabled PRIVATE ZLOG_DISABLE_LOG=1)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(test_zlog_disabled PRIVATE -Wall -Wextra -Wpedantic -Wformat=2)
    endif()
    add_test(NAME zlog_disabled COMMAND test_zlog_disabled)

    # Smoke test linking directly against the built zlog::zlog library target
    add_executable(test_zlog_target tests/test_zlog_target.c)
    target_link_libraries(test_zlog_target PRIVATE zlog::zlog)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(test_zlog_target PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME zlog_target_link COMMAND test_zlog_target)
endif()

if(ZLOG_INSTALL)
    install(TARGETS zlog
        EXPORT zlogTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )

    install(EXPORT zlogTargets
        FILE zlogTargets.cmake
        NAMESPACE zlog::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/zlog
    )

    configure_package_config_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/zlogConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/zlogConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/zlog
    )

    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/zlogConfigVersion.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
    )

    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/zlogConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/zlogConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/zlog
    )

    # Compute relocatable prefix relative to pkgconfig dir (supports custom --prefix and multiarch libdirs)
    file(RELATIVE_PATH ZLOG_PC_PREFIX_REL
        "/${CMAKE_INSTALL_LIBDIR}/pkgconfig"
        "/"
    )
    string(REGEX REPLACE "/$" "" ZLOG_PC_PREFIX_REL "${ZLOG_PC_PREFIX_REL}")

    configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/zlog.pc.in
        ${CMAKE_CURRENT_BINARY_DIR}/zlog.pc
        @ONLY
    )

    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/zlog.pc
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
    )
endif()
