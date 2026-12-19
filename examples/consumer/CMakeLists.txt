cmake_minimum_required(VERSION 3.21)
project(QuirewisePixelConsumer C)

find_package(QuirewisePixel 1.0 CONFIG REQUIRED)

add_executable(pixel_consumer main.c)
target_compile_features(pixel_consumer PRIVATE c_std_11)
target_link_libraries(pixel_consumer PRIVATE Quirewise::Pixel)
