cmake_minimum_required(VERSION 4.3)
project(VST_PLUGIN_EQ_PL C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(VST_PLUGIN_EQ_PL STATIC src/library.c)
if(NOT MSVC)
    target_link_libraries(VST_PLUGIN_EQ_PL PUBLIC m)
endif()

# отдельная сборка ядра позволяет отключить автовекторизацию только для бенчмарка
add_executable(eq_benchmark src/benchmark.c src/library.c)
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    target_compile_options(eq_benchmark PRIVATE
            $<$<COMPILE_LANGUAGE:C>:-fno-vectorize>
            $<$<COMPILE_LANGUAGE:C>:-fno-slp-vectorize>)
elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_compile_options(eq_benchmark PRIVATE $<$<COMPILE_LANGUAGE:C>:-fno-tree-vectorize>)
endif()
if(NOT MSVC)
    target_link_libraries(eq_benchmark PRIVATE m)
endif()

option(EQ_ENABLE_NEON "Use the ARM64 NEON stereo kernel when available" ON)
set(eq_arch "${CMAKE_SYSTEM_PROCESSOR}")
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
    set(eq_arch "${CMAKE_OSX_ARCHITECTURES}")
endif()

enable_testing()
if(EQ_ENABLE_NEON AND eq_arch MATCHES "^(arm64|aarch64)$" AND
        CMAKE_C_COMPILER_ID MATCHES "Clang|GNU" AND (APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    enable_language(ASM)
    foreach(target IN ITEMS VST_PLUGIN_EQ_PL eq_benchmark)
        target_sources(${target} PRIVATE src/stereo_neon.S)
        target_compile_definitions(${target} PRIVATE EQ_USE_NEON=1)
    endforeach()

    add_executable(neon_tests src/test_neon.c)
    target_link_libraries(neon_tests PRIVATE VST_PLUGIN_EQ_PL)
    add_test(NAME neon_tests COMMAND neon_tests)
endif()

add_executable(biquad_tests src/test_biquad.c)
target_link_libraries(biquad_tests PRIVATE VST_PLUGIN_EQ_PL)
add_test(NAME biquad_tests COMMAND biquad_tests)

add_executable(stereo_eq_tests src/test_stereo_eq.c)
target_link_libraries(stereo_eq_tests PRIVATE VST_PLUGIN_EQ_PL)
add_test(NAME stereo_eq_tests COMMAND stereo_eq_tests)

add_executable(response_tests src/test_response.c)
target_link_libraries(response_tests PRIVATE VST_PLUGIN_EQ_PL)
add_test(NAME response_tests COMMAND response_tests)

add_executable(smoothing_tests src/test_smoothing.c)
target_link_libraries(smoothing_tests PRIVATE VST_PLUGIN_EQ_PL)
add_test(NAME smoothing_tests COMMAND smoothing_tests)

option(EQ_BUILD_VST3 "Build the DwskrtwEQ VST3 plug-in" ON)
if(EQ_BUILD_VST3)
    enable_language(CXX)
    set_target_properties(VST_PLUGIN_EQ_PL PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_include_directories(VST_PLUGIN_EQ_PL PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    add_subdirectory(src/vst3)
endif()
