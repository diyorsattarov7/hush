find_package(PkgConfig REQUIRED)
find_package(LibDataChannel CONFIG REQUIRED)

pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
    libavcodec
    libavutil
    libavformat
)

add_executable(hush-device
    src/main.cpp
    src/hush/logging.cpp
    src/hush/video_encoder.cpp
    src/hush/video_muxer.cpp
    src/hush/video_streamer.cpp
)

target_include_directories(hush-device PRIVATE include)

target_compile_options(hush-device PRIVATE
    -O2
    -Wall
    -Wextra
)

target_link_libraries(hush-device PRIVATE
    PkgConfig::FFMPEG
    LibDataChannel::LibDataChannel
    spdlog::spdlog
)
