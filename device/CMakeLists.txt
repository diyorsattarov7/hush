find_package(PkgConfig REQUIRED)

pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
    libavcodec
    libavutil
    libavformat
)

add_executable(hush-device
    src/main.cpp
    src/video_encoder.cpp
    src/video_muxer.cpp
)

target_include_directories(hush-device PRIVATE
    include
)

target_compile_options(hush-device PRIVATE
    -O2
    -Wall
    -Wextra
)

target_link_libraries(hush-device PRIVATE
    PkgConfig::FFMPEG
)
