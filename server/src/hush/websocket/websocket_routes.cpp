#include <hush/websocket/websocket_routes.hpp>

#include <beauty/websocket_session.hpp>

#include <spdlog/spdlog.h>

#include <string>
#include <string_view>
#include <utility>

void add_websocket_routes(beauty::server &server, websocket_hub &hub)
{
	beauty::ws_handler handler;

	handler.on_connect = [&hub](const beauty::ws_context &ctx) {
		hub.add(ctx);
		auto session = ctx.ws_session.lock();

		spdlog::warn("WebSocket registered: {} session={}", ctx.uuid,
			     static_cast<const void *>(session.get()));

		spdlog::info("WebSocket connected: {} ({} clients)", ctx.uuid,
			     hub.size());

		hub.send(ctx.uuid,
			 R"({"type":"connected","message":"Welcome to Hush"})");
	};

	handler.on_receive = [&hub](const beauty::ws_context &ctx,
				    const char *data, std::size_t size,
				    bool is_text) {
		if (!is_text)
			return;

		std::string_view message(data, size);

		spdlog::debug("WebSocket received: {}", message);

		hub.send(ctx.uuid, message);
	};

	handler.on_disconnect = [&hub](const beauty::ws_context &ctx) {
		spdlog::warn("WebSocket disconnecting: {}", ctx.uuid);

		hub.remove(ctx);

		spdlog::warn("WebSocket disconnected: {} ({} clients)",
			     ctx.uuid, hub.size());
	};

	server.add_route("/api/ws").ws(std::move(handler));
}
