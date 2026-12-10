find_package(PkgConfig REQUIRED)
find_package(LibDataChannel CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)

pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
    libavcodec
    libavutil
    libavformat
)

add_executable(hush-device
    src/main.cpp
    src/logging.cpp
    src/video_encoder.cpp
    src/video_muxer.cpp
    src/video_streamer.cpp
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
