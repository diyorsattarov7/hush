find_package(LibDataChannel CONFIG REQUIRED)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
find_package(SQLite3 REQUIRED)

add_library(hush-auth STATIC
    src/hush/auth/credential.cpp
    src/hush/auth/credential_repository.cpp
)

target_include_directories(hush-auth PUBLIC
    include
)

target_compile_options(hush-auth PRIVATE
    -O2
    -Wall
    -Wextra
)

target_link_libraries(hush-auth PUBLIC
    OpenSSL::Crypto
    SQLite::SQLite3
)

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
    hush-auth
    hush-media
    beauty::beauty
    spdlog::spdlog
    Boost::json
)

if(HUSH_BUILD_SFU)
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

add_executable(hush-credential-test
    tests/credential_test.cpp
)

target_link_libraries(hush-credential-test PRIVATE
    hush-auth
)

add_executable(hush-credential-repository-test
    tests/credential_repository_test.cpp
)

target_link_libraries(hush-credential-repository-test PRIVATE
    hush-auth
)

add_executable(hush-admin
    tools/admin.cpp
)

target_link_libraries(hush-admin PRIVATE
    hush-auth
)

target_compile_options(hush-admin PRIVATE
    -O2
    -Wall
    -Wextra
)
