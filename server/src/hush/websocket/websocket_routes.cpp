#include <hush/websocket/websocket_routes.hpp>

#include <cstddef>
#include <string_view>
#include <utility>

namespace hush
{

void add_websocket_routes(beauty::server &server, signaling_handler &signaling)
{
    beauty::ws_handler handler;

    handler.on_connect = [&signaling](const beauty::ws_context &ctx) { signaling.on_connect(ctx); };

    handler.on_receive = [&signaling](const beauty::ws_context &ctx, const char *data,
                                      std::size_t size, bool is_text)
    {
        if (!is_text)
            return;

        signaling.on_receive(ctx, std::string_view(data, size));
    };

    handler.on_disconnect = [&signaling](const beauty::ws_context &ctx)
    { signaling.on_disconnect(ctx); };

    server.add_route("/api/ws").ws(std::move(handler));
}

} // namespace hush
