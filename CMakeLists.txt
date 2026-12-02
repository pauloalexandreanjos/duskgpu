cmake_minimum_required(VERSION 3.20)

project(DuskGPU LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(DuskGPU
    src/renderer.cpp
    src/gpu_resources.cpp
    src/sprite.cpp
    src/text.cpp
    src/video.cpp
)

add_library(DuskGPU::DuskGPU ALIAS DuskGPU)

target_include_directories(DuskGPU
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

include_directories($<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>)

add_executable(showcase
    src/demo/sdl_main.cpp
    src/demo/showcase.cpp)

add_executable(light_demo
    src/demo/light_main.cpp
    src/demo/light_demo.cpp)

find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(SDL3_ttf CONFIG REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswscale libswresample)

target_link_libraries(DuskGPU PUBLIC SDL3::SDL3)
target_link_libraries(DuskGPU PUBLIC SDL3_image::SDL3_image)
target_link_libraries(DuskGPU PUBLIC SDL3_ttf::SDL3_ttf)
target_link_libraries(DuskGPU PRIVATE PkgConfig::FFMPEG)

target_link_libraries(showcase PUBLIC DuskGPU)
target_link_libraries(light_demo PRIVATE DuskGPU::DuskGPU)

include(CTest)

if(BUILD_TESTING)
    include(FetchContent)

    cmake_policy(SET CMP0135 NEW)

    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip
    )

    FetchContent_MakeAvailable(googletest)

    add_executable(duskgpu_tests
        tests/project_tests.cpp
        tests/renderer_tests.cpp
        tests/font_atlas_tests.cpp
        tests/video_tests.cpp
        src/renderer.cpp
        src/gpu_resources.cpp
        src/sprite.cpp
        src/text.cpp
        src/video.cpp
        src/demo/showcase.cpp
    )

    target_include_directories(duskgpu_tests
        PRIVATE src
    )

    target_link_libraries(duskgpu_tests
        PRIVATE
            GTest::gtest_main
            SDL3::SDL3
            SDL3_image::SDL3_image
            SDL3_ttf::SDL3_ttf
            PkgConfig::FFMPEG
    )

    target_compile_definitions(duskgpu_tests PRIVATE
        DUSKGPU_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

    include(GoogleTest)
    gtest_discover_tests(duskgpu_tests)
endif()
