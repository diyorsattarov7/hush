#include <hush/websocket/websocket_routes.hpp>

#include <spdlog/spdlog.h>

#include <cstddef>
#include <string_view>
#include <utility>

namespace hush
{

void add_websocket_routes(beauty::server &server, websocket_hub &hub)
{
    beauty::ws_handler handler;

    handler.on_connect = [&hub](const beauty::ws_context &ctx)
    {
        if (!hub.add(ctx))
        {
            spdlog::error("Failed to register WebSocket: {}", ctx.uuid);
            return;
        }

        spdlog::info("WebSocket connected: {} ({} clients)", ctx.uuid, hub.size());

        hub.send(ctx.uuid, R"({"type":"connected"})");
    };

    handler.on_receive =
        [&hub](const beauty::ws_context &ctx, const char *data, std::size_t size, bool is_text)
    {
        if (!is_text)
            return;

        std::string_view message(data, size);

        spdlog::debug("WebSocket received {} bytes from {}", size, ctx.uuid);

        hub.send(ctx.uuid, message);
    };

    handler.on_disconnect = [&hub](const beauty::ws_context &ctx)
    {
        hub.remove(ctx);

        spdlog::info("WebSocket disconnected: {} ({} clients)", ctx.uuid, hub.size());
    };

    server.add_route("/api/ws").ws(std::move(handler));
}

} // namespace hush
