#include <hush/devices/device_registry.hpp>
#include <hush/signaling/signaling_handler.hpp>
#include <hush/streaming/stream_manager.hpp>
#include <hush/websocket/websocket_hub.hpp>
#include <hush/websocket/websocket_routes.hpp>

#include <beauty/beauty.hpp>

#include <spdlog/logger.h>
#include <spdlog/sinks/daily_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <exception>
#include <filesystem>
#include <memory>

int main()
{
    try
    {
        std::filesystem::create_directories("logs");

        auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();

        auto file_sink = std::make_shared<spdlog::sinks::daily_file_sink_mt>("logs/hush-server.log",
                                                                             0, 0, false, 30);

        auto logger = std::make_shared<spdlog::logger>(
            "hush-server", spdlog::sinks_init_list{console_sink, file_sink});

        logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
        logger->set_level(spdlog::level::debug);
        logger->flush_on(spdlog::level::info);

        spdlog::set_default_logger(logger);

        spdlog::info("Starting hush-server");

        beauty::application app;

        hush::websocket_hub hub;
        hush::device_registry devices;
        hush::stream_manager streams;

        hush::signaling_handler signaling(hub, devices, streams);

        beauty::server server(app);

        server.concurrency(4);

        hush::add_websocket_routes(server, signaling);

        server.add_route("/api/health")
            .get(
                [](const auto &, auto &response)
                {
                    spdlog::debug("Handling GET /api/health");

                    response.set("Content-Type", "application/json");
                    response.body() = R"({"status":"ok","service":"hush-server"})";
                });

        spdlog::info("Listening on 0.0.0.0:8082");

        server.listen(8082, "0.0.0.0");
        server.wait();

        spdlog::info("Hush server stopped");
    }
    catch (const std::exception &error)
    {
        spdlog::critical("Fatal server error: {}", error.what());
        return 1;
    }

    return 0;
}
