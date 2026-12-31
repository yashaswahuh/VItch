cmake_minimum_required(VERSION 3.21)
project(VItch VERSION 0.5.0 LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "VItch requires 64-bit Windows (x64)")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT (/MT) so VItch.asi has zero dependency on VC++ redistributables.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(VICEHOOK_SDK "${CMAKE_SOURCE_DIR}/third_party/vicehook/SDK" CACHE PATH "ViceHook SDK directory (inc/ and lib/)")

add_library(VItch SHARED
    src/main.cpp
    src/safety.cpp
    src/logger.cpp
    src/updater.cpp
    src/catalog.cpp
    src/features.cpp
    src/garage_wardrobe.cpp
    src/sandbox.cpp
    src/spooner.cpp
    src/director.cpp
    src/media_phone.cpp
    src/companion_server.cpp
    src/mod_host.cpp
    src/ui.cpp
    src/bridge.cpp
    src/vitch_resources.rc
)

set_target_properties(VItch PROPERTIES
    OUTPUT_NAME "VItch"
    SUFFIX ".asi"
    PREFIX ""
)

target_include_directories(VItch PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${VICEHOOK_SDK}/inc"
)

target_link_libraries(VItch PRIVATE
    "${VICEHOOK_SDK}/lib/ViceHook.lib"
    ws2_32
    bcrypt
    ole32
    windowscodecs
    winhttp
)

target_compile_definitions(VItch PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    VITCH_VERSION_STR="${PROJECT_VERSION}"
)

if(MSVC)
    target_compile_options(VItch PRIVATE
        /W4
        /WX
        /utf-8
        /permissive-
    )
    # High-entropy 64-bit ASLR guarantees VItch never occupies low virtual addresses
    # reserved by Tequila Native or other compatibility layers.
    target_link_options(VItch PRIVATE
        /DYNAMICBASE
        /HIGHENTROPYVA
        "/MAP:${CMAKE_BINARY_DIR}/VItch.map"
    )
endif()

option(VITCH_BUILD_SIM "Build ViceHook plugin simulator (vhsim) for offline testing" ON)
if(VITCH_BUILD_SIM AND EXISTS "${VICEHOOK_SDK}/sim/CMakeLists.txt")
    add_subdirectory("${VICEHOOK_SDK}/sim" vhsim-build)
endif()

if(VITCH_BUILD_SIM)
    add_executable(vitch_companion_tests
        tests/companion_tests.cpp
    )
    target_include_directories(vitch_companion_tests PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_link_libraries(vitch_companion_tests PRIVATE bcrypt)
    if(MSVC)
        target_compile_options(vitch_companion_tests PRIVATE /W4 /WX /utf-8 /permissive-)
    endif()
endif()
