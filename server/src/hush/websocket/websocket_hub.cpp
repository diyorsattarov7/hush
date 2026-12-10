#include <hush/websocket/websocket_hub.hpp>

#include <beauty/websocket_session.hpp>

#include <spdlog/spdlog.h>

#include <string>
#include <utility>
#include <vector>

void websocket_hub::add(const beauty::ws_context &ctx)
{
	auto session = ctx.ws_session.lock();

	if (!session)
		return;

	std::lock_guard lock(mutex_);

	clients_[ctx.uuid] = std::move(session);
}

void websocket_hub::remove(const beauty::ws_context &ctx)
{
	std::lock_guard lock(mutex_);

	clients_.erase(ctx.uuid);
}

void websocket_hub::send(std::string_view uuid, std::string_view message)
{
	std::shared_ptr<beauty::websocket_session> session;

	{
		std::lock_guard lock(mutex_);

		auto it = clients_.find(std::string(uuid));

		if (it == clients_.end())
			return;

		session = it->second;
	}

	session->send(std::string(message));
}

void websocket_hub::broadcast(std::string_view message)
{
	std::vector<std::shared_ptr<beauty::websocket_session>> sessions;

	{
		std::lock_guard lock(mutex_);

		for (const auto &[uuid, session] : clients_)
			sessions.push_back(session);
	}

	spdlog::warn("WebSocket broadcast: {} active sessions",
		     sessions.size());

	for (auto &session : sessions)
		session->send(std::string(message));
}

std::size_t websocket_hub::size() const
{
	std::lock_guard lock(mutex_);

	return clients_.size();
}
