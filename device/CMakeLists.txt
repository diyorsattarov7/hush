find_package(PkgConfig REQUIRED)
find_package(LibDataChannel CONFIG REQUIRED)
find_package(Boost CONFIG REQUIRED COMPONENTS json)

pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
    libavcodec
    libavutil
    libavformat
)

add_executable(hush-device
    src/main.cpp
    src/hush/logging.cpp
    src/hush/video/video_encoder.cpp
    src/hush/video/video_muxer.cpp
    src/hush/streaming/video_streamer.cpp
)

target_include_directories(hush-device PRIVATE include)

target_compile_options(hush-device PRIVATE
    -O2
    -Wall
    -Wextra
)

target_link_libraries(hush-device PRIVATE
    hush-common
    PkgConfig::FFMPEG
    LibDataChannel::LibDataChannel
    spdlog::spdlog
    Boost::json
)

if(HUSH_ENABLE_LIBCAMERA)
    pkg_check_modules(LIBCAMERA REQUIRED IMPORTED_TARGET
        libcamera
    )

    target_sources(hush-device PRIVATE
        src/hush/camera/camera_capture.cpp
    )

    target_link_libraries(hush-device PRIVATE
        PkgConfig::LIBCAMERA
    )

    target_compile_definitions(hush-device PRIVATE
        HUSH_HAS_LIBCAMERA=1
    )
endif()
