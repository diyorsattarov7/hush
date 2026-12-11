cmake_minimum_required(VERSION 3.25)

project(hush
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(HUSH_BUILD_DEVICE "Build Hush device" ON)
option(HUSH_BUILD_SERVER "Build Hush server" OFF)
option(HUSH_ENABLE_LIBCAMERA "Enable libcamera capture" OFF)
option(HUSH_BUILD_SFU "Build Hush SFU prototype" OFF)

find_package(spdlog CONFIG REQUIRED)

add_library(hush-common INTERFACE)

target_include_directories(hush-common INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/common/include"
)

if(HUSH_BUILD_DEVICE)
    add_subdirectory(device)
endif()

if(HUSH_BUILD_SERVER)
    set(BEAUTY_SOURCE_DIR
        "$ENV{HOME}/external/beauty"
        CACHE PATH "Path to the Beauty source directory"
    )

    if(NOT EXISTS "${BEAUTY_SOURCE_DIR}/CMakeLists.txt")
        message(FATAL_ERROR
            "Beauty not found at ${BEAUTY_SOURCE_DIR}. "
            "Set -DBEAUTY_SOURCE_DIR to the correct path."
        )
    endif()

    find_package(Boost CONFIG REQUIRED COMPONENTS json)

    set(BEAUTY_BUILD_EXAMPLES OFF CACHE BOOL "Build Beauty examples" FORCE)
    set(BUILD_TESTING OFF CACHE BOOL "Build tests" FORCE)

    add_subdirectory(
        "${BEAUTY_SOURCE_DIR}"
        "${CMAKE_BINARY_DIR}/beauty"
    )

    add_subdirectory(server)
endif()
