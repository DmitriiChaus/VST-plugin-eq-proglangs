cmake_minimum_required(VERSION 4.3)
project(VST_PLUGIN_EQ_PL C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(VST_PLUGIN_EQ_PL STATIC library.c)
if(NOT MSVC)
    target_link_libraries(VST_PLUGIN_EQ_PL PUBLIC m)
endif()

enable_testing()
add_executable(biquad_tests test_biquad.c)
target_link_libraries(biquad_tests PRIVATE VST_PLUGIN_EQ_PL)
add_test(NAME biquad_tests COMMAND biquad_tests)