#include <hush/auth/credential_repository.hpp>
#include <hush/devices/device_registry.hpp>
#include <hush/signaling/signaling_handler.hpp>
#include <hush/streaming/stream_manager.hpp>
#include <hush/websocket/websocket_hub.hpp>
#include <hush/websocket/websocket_routes.hpp>

#include <beauty/beauty.hpp>
#include <boost/asio/signal_set.hpp>

#include <spdlog/logger.h>
#include <spdlog/sinks/daily_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#include <sys/stat.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <exception>
#include <filesystem>
#include <memory>
#include <thread>

int main()
{
    try
    {
        ::umask(S_IRWXG | S_IRWXO);
        std::filesystem::create_directories("logs");
        std::filesystem::create_directories("data");
        std::filesystem::permissions("data", std::filesystem::perms::owner_all,
                                     std::filesystem::perm_options::replace);
        if (std::filesystem::exists("data/hush.db"))
            std::filesystem::permissions("data/hush.db",
                                         std::filesystem::perms::owner_read |
                                             std::filesystem::perms::owner_write,
                                         std::filesystem::perm_options::replace);
        hush::auth::credential_repository credentials("data/hush.db", "server/migrations");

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

        hush::signaling_handler signaling(hub, devices, streams, credentials);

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

        std::atomic<bool> shutdown_requested{false};

        boost::asio::signal_set signals(app.ioc(), SIGINT, SIGTERM);

        signals.async_wait(
            [&shutdown_requested](const boost::system::error_code &error, int)
            {
                if (!error)
                    shutdown_requested.store(true);
            });

        server.listen(8082, "0.0.0.0");
        std::jthread maintenance_thread(
            [&signaling](std::stop_token stop_token)
            {
                while (!stop_token.stop_requested())
                {
                    std::this_thread::sleep_for(std::chrono::seconds(1));
                    if (stop_token.stop_requested())
                        break;

                    try
                    {
                        signaling.maintain_sessions();
                    }
                    catch (const std::exception &error)
                    {
                        spdlog::error("Session maintenance failed: {}", error.what());
                    }
                }
            });

        while (!shutdown_requested.load() && !app.is_stopped())
            std::this_thread::sleep_for(std::chrono::milliseconds(50));

        spdlog::info("Server shutdown requested");

        maintenance_thread.request_stop();
        maintenance_thread.join();

        spdlog::info("Session maintenance stopped");

        signaling.shutdown();

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);

        while (hub.size() != 0 && !app.is_stopped() && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }

        if (hub.size() != 0)
            spdlog::warn("{} WebSocket connections remain during shutdown", hub.size());
        else
            spdlog::info("All WebSocket connections closed");

        app.stop();
        server.stop();

        spdlog::info("Hush server stopped");
    }
    catch (const std::exception &error)
    {
        spdlog::critical("Fatal server error: {}", error.what());
        return 1;
    }

    return 0;
}
