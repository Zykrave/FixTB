cmake_minimum_required(VERSION 3.24)
cmake_policy(SET CMP0091 NEW)

project(FixTB VERSION 0.1.0 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "FixTB only targets Windows 11 (x64).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Statically link the C++ runtime (/MT in Release, /MTd in Debug)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_compile_definitions(
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
    FIXTB_VERSION="${PROJECT_VERSION}"
    FIXTB_VERSION_W=L"${PROJECT_VERSION}"
)

if(MSVC)
    add_compile_options(/W4 /permissive- /EHsc /utf-8)
endif()

add_subdirectory(src/app)
add_subdirectory(src/tap)

option(FIXTB_BUILD_TESTS "Build automated updater tests" OFF)
if(FIXTB_BUILD_TESTS)
    add_subdirectory(tests)
endif()
