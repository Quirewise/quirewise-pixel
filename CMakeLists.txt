cmake_minimum_required(VERSION 3.21)
project(QuirewisePixel VERSION 1.0.0 LANGUAGES C)

# Quirewise Pixel: standalone raw-pixel algorithms in ISO C11.
#
# Self-contained: no third-party or sibling package dependencies.  The only
# link dependency is the C standard library.  The public header is
# include/quirewise/pixel/pixel.h; nothing under src/ is installed.

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)
include(CheckLinkerFlag)

# Reproducible binaries: omit the PE build timestamp when the active linker
# accepts the flag. Probing keeps GCC MinGW/MSVC reproducible and lets
# toolchains whose linkers reject the flag (for example Zig CC) build as-is.
set(QW_PIXEL_NO_TIMESTAMP_LINK_OPTIONS "")
if(MINGW)
    check_linker_flag(C "-Wl,--no-insert-timestamp"
        QW_PIXEL_LINKER_NO_INSERT_TIMESTAMP)
    if(QW_PIXEL_LINKER_NO_INSERT_TIMESTAMP)
        set(QW_PIXEL_NO_TIMESTAMP_LINK_OPTIONS "-Wl,--no-insert-timestamp")
    endif()
elseif(MSVC)
    check_linker_flag(C "/Brepro" QW_PIXEL_LINKER_BREPRO)
    if(QW_PIXEL_LINKER_BREPRO)
        set(QW_PIXEL_NO_TIMESTAMP_LINK_OPTIONS "/Brepro")
    endif()
endif()

option(QUIREWISE_PIXEL_BUILD_SHARED "Build as a shared library" OFF)
option(QUIREWISE_PIXEL_BUILD_EXAMPLES "Build the direct-call example" ON)
option(QUIREWISE_PIXEL_BUILD_BENCH "Build the pixelbench tool" ON)

if(QUIREWISE_PIXEL_BUILD_SHARED)
    set(QW_LIBRARY_TYPE SHARED)
else()
    set(QW_LIBRARY_TYPE STATIC)
endif()

set(QW_PIXEL_SOURCES
    src/pixel_core.c
    src/pixel_sample.c
    src/pixel_composite.c
    src/pixel_native.c)

add_library(quirewise_pixel ${QW_LIBRARY_TYPE} ${QW_PIXEL_SOURCES})
add_library(Quirewise::Pixel ALIAS quirewise_pixel)
set_target_properties(quirewise_pixel PROPERTIES
    EXPORT_NAME Pixel
    OUTPUT_NAME quirewise_pixel
    POSITION_INDEPENDENT_CODE ON
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    C_VISIBILITY_PRESET hidden
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR})
if(QUIREWISE_PIXEL_BUILD_SHARED)
    target_compile_definitions(quirewise_pixel
        PRIVATE QUIREWISE_PIXEL_BUILDING_SHARED)
    target_compile_definitions(quirewise_pixel
        INTERFACE QUIREWISE_PIXEL_SHARED)
    if(QW_PIXEL_NO_TIMESTAMP_LINK_OPTIONS)
        target_link_options(quirewise_pixel PRIVATE
            ${QW_PIXEL_NO_TIMESTAMP_LINK_OPTIONS})
    endif()
endif()
target_compile_features(quirewise_pixel PUBLIC c_std_11)
target_include_directories(quirewise_pixel
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(MSVC)
    target_compile_options(quirewise_pixel PRIVATE /W4)
else()
    target_compile_options(quirewise_pixel PRIVATE -Wall -Wextra -Wpedantic
        -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wconversion
        -Wsign-conversion)
endif()

# ---------------------------------------------------------------- examples --

if(QUIREWISE_PIXEL_BUILD_EXAMPLES)
    add_executable(pixel_consumer examples/consumer/main.c)
    target_compile_features(pixel_consumer PRIVATE c_std_11)
    target_link_libraries(pixel_consumer PRIVATE Quirewise::Pixel)
    if(MSVC)
        target_compile_options(pixel_consumer PRIVATE /W4)
    else()
        target_compile_options(pixel_consumer PRIVATE -Wall -Wextra -Wpedantic
            -Wshadow -Wstrict-prototypes -Wmissing-prototypes)
    endif()
    add_executable(pixel_native_consumer examples/native_consumer/main.c)
    target_compile_features(pixel_native_consumer PRIVATE c_std_11)
    target_link_libraries(pixel_native_consumer PRIVATE Quirewise::Pixel)
    if(MSVC)
        target_compile_options(pixel_native_consumer PRIVATE /W4)
    else()
        target_compile_options(pixel_native_consumer PRIVATE -Wall -Wextra
            -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes)
    endif()
endif()

# ------------------------------------------------------------------- bench --

if(QUIREWISE_PIXEL_BUILD_BENCH)
    add_executable(pixelbench tools/pixelbench.c)
    target_compile_features(pixelbench PRIVATE c_std_11)
    target_link_libraries(pixelbench PRIVATE Quirewise::Pixel)
    if(MSVC)
        target_compile_options(pixelbench PRIVATE /W4)
    else()
        target_compile_options(pixelbench PRIVATE -Wall -Wextra -Wpedantic
            -Wshadow -Wstrict-prototypes -Wmissing-prototypes)
    endif()
endif()

# ------------------------------------------------------------------ install --

install(TARGETS quirewise_pixel EXPORT QuirewisePixelTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES README.md LICENSE
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/quirewise-pixel)
install(DIRECTORY docs/
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/quirewise-pixel/docs)
install(EXPORT QuirewisePixelTargets
    NAMESPACE Quirewise::
    FILE QuirewisePixelTargets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewisePixel)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/QuirewisePixelConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewisePixelConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewisePixel)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewisePixelConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewisePixelConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewisePixelConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewisePixel)

# ------------------------------------------------------------------- tests --

if(BUILD_TESTING)
    function(qw_pixel_test name source)
        add_executable(${name} ${source})
        target_compile_features(${name} PRIVATE c_std_11)
        target_link_libraries(${name} PRIVATE Quirewise::Pixel)
        if(MSVC)
            target_compile_options(${name} PRIVATE /W4)
        else()
            target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic
                -Wshadow -Wstrict-prototypes -Wmissing-prototypes)
        endif()
        add_test(NAME ${name} COMMAND ${name})
    endfunction()

    qw_pixel_test(quirewise_pixel_test tests/pixel_test.c)
    qw_pixel_test(quirewise_pixel_sample_test tests/sample_test.c)
    qw_pixel_test(quirewise_pixel_composite_test tests/composite_test.c)
    qw_pixel_test(quirewise_pixel_fuzz_smoke tests/fuzz_smoke.c)
    qw_pixel_test(quirewise_pixel_native_test tests/native_test.c)
    target_compile_definitions(quirewise_pixel_native_test PRIVATE
        QUIREWISE_PIXEL_NATIVE_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/native")
endif()
