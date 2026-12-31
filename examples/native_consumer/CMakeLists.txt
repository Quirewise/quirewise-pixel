cmake_minimum_required(VERSION 3.21)
project(QuirewisePixelNativeConsumer C)

# Installed-package consumer only: no source-tree fallback, no extra include
# paths.  Quirewise::Pixel carries the installed public headers and library.
find_package(QuirewisePixel 1.0 CONFIG REQUIRED)

add_executable(pixel_native_consumer main.c)
target_compile_features(pixel_native_consumer PRIVATE c_std_11)
target_link_libraries(pixel_native_consumer PRIVATE Quirewise::Pixel)
