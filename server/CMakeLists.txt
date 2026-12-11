add_executable(hush-server
    src/main.cpp
    src/hush/devices/device_registry.cpp
    src/hush/signaling/signaling_handler.cpp
    src/hush/streaming/stream_manager.cpp
    src/hush/websocket/websocket_hub.cpp
    src/hush/websocket/websocket_routes.cpp
)

target_include_directories(hush-server PRIVATE
    include
)

target_compile_options(hush-server PRIVATE
    -O2
    -Wall
    -Wextra
)

target_link_libraries(hush-server PRIVATE
    beauty::beauty
    spdlog::spdlog
    Boost::json
)

if(HUSH_BUILD_SFU)
    find_package(LibDataChannel CONFIG REQUIRED)

    add_library(hush-media STATIC
        src/hush/media/media_publisher.cpp
        src/hush/media/media_subscriber.cpp
        src/hush/media/media_stream.cpp
    )

    target_include_directories(hush-media PUBLIC
        include
    )

    target_compile_options(hush-media PRIVATE
        -O2
        -Wall
        -Wextra
    )

    target_link_libraries(hush-media PUBLIC
        hush-common
        LibDataChannel::LibDataChannel
        spdlog::spdlog
    )

    add_executable(hush-sfu
        prototypes/sfu.cpp
    )

    target_link_libraries(hush-sfu PRIVATE
        hush-media
    )

    target_compile_options(hush-sfu PRIVATE
        -O2
        -Wall
        -Wextra
    )
endif()
