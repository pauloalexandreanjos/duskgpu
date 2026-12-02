cmake_minimum_required(VERSION 3.21)

# vcpkg installs manifest features during project(), so select dependencies first.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(DUSKGPU_TESTING_DEFAULT ON)
else()
    set(DUSKGPU_TESTING_DEFAULT OFF)
endif()
option(BUILD_TESTING "Build tests" ${DUSKGPU_TESTING_DEFAULT})
if(BUILD_TESTING)
    list(APPEND VCPKG_MANIFEST_FEATURES tests)
endif()

option(DUSKGPU_USE_SYSTEM_SDL "Use system SDL3, SDL3_image and SDL3_ttf instead of vcpkg" OFF)
if(NOT DUSKGPU_USE_SYSTEM_SDL)
    list(APPEND VCPKG_MANIFEST_FEATURES sdl)
endif()

project(DuskGPU LANGUAGES CXX)

option(DUSKGPU_BUILD_DEMOS "Build the SDL demos" ${PROJECT_IS_TOP_LEVEL})

if(DUSKGPU_USE_SYSTEM_SDL)
    # Skip the prefixes and find roots injected by the vcpkg toolchain.
    # Explicit SDL3_DIR / SDL3_image_DIR / SDL3_ttf_DIR overrides still work.
    foreach(sdl_package IN ITEMS SDL3 SDL3_image SDL3_ttf)
        if(DEFINED _VCPKG_INSTALLED_DIR)
            string(FIND "${${sdl_package}_DIR}" "${_VCPKG_INSTALLED_DIR}/" vcpkg_prefix)
            if(vcpkg_prefix EQUAL 0)
                message(FATAL_ERROR
                    "${sdl_package}_DIR points to vcpkg. Configure system SDL in a fresh "
                    "build directory (for example, cmake --preset vcpkg-system-sdl).")
            endif()
        endif()
        find_package(${sdl_package} CONFIG REQUIRED
            NO_CMAKE_PATH NO_CMAKE_ENVIRONMENT_PATH NO_PACKAGE_ROOT_PATH
            NO_CMAKE_FIND_ROOT_PATH)
        message(STATUS "System ${sdl_package}: ${${sdl_package}_DIR}")
    endforeach()
else()
    find_package(SDL3 CONFIG REQUIRED)
    find_package(SDL3_image CONFIG REQUIRED)
    find_package(SDL3_ttf CONFIG REQUIRED)
endif()
find_package(FFMPEG REQUIRED)
find_package(Threads REQUIRED)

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

target_compile_features(DuskGPU PUBLIC cxx_std_20)
target_include_directories(DuskGPU PRIVATE ${FFMPEG_INCLUDE_DIRS})
target_link_directories(DuskGPU PRIVATE ${FFMPEG_LIBRARY_DIRS})
target_link_libraries(DuskGPU
    PUBLIC SDL3::SDL3 SDL3_image::SDL3_image SDL3_ttf::SDL3_ttf
    PRIVATE ${FFMPEG_LIBRARIES} Threads::Threads
)

if(DUSKGPU_BUILD_DEMOS)
    add_executable(showcase src/demo/sdl_main.cpp src/demo/showcase.cpp)
    target_link_libraries(showcase PRIVATE DuskGPU::DuskGPU)

    add_executable(light_demo src/demo/light_main.cpp src/demo/light_demo.cpp)
    target_link_libraries(light_demo PRIVATE DuskGPU::DuskGPU)
endif()

include(CTest)

if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)

    add_executable(duskgpu_tests
        tests/project_tests.cpp
        tests/renderer_tests.cpp
        tests/font_atlas_tests.cpp
        tests/video_tests.cpp
        src/demo/showcase.cpp
    )

    target_include_directories(duskgpu_tests
        PRIVATE src
    )

    target_link_libraries(duskgpu_tests
        PRIVATE
            GTest::gtest_main
            DuskGPU::DuskGPU
    )

    target_compile_definitions(duskgpu_tests PRIVATE
        DUSKGPU_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

    include(GoogleTest)
    gtest_discover_tests(duskgpu_tests)
endif()
