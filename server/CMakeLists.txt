add_executable(hush-server
    src/main.cpp
    src/hush/devices/device_registry.cpp
    src/hush/websocket/websocket_hub.cpp
    src/hush/websocket/websocket_routes.cpp
    src/hush/streaming/stream_manager.cpp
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
