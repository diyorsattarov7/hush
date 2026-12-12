#include <hush/websocket/websocket_hub.hpp>

#include <beauty/websocket_session.hpp>

#include <utility>
#include <vector>

namespace hush
{

bool websocket_hub::add(const beauty::ws_context &ctx)
{
    auto session = ctx.ws_session.lock();

    if (!session)
        return false;

    std::lock_guard lock(mutex_);

    return clients_.try_emplace(ctx.uuid, std::move(session)).second;
}

void websocket_hub::remove(const beauty::ws_context &ctx)
{
    std::lock_guard lock(mutex_);

    clients_.erase(ctx.uuid);
}

bool websocket_hub::send(std::string_view uuid, std::string_view message)
{
    std::shared_ptr<beauty::websocket_session> session;

    {
        std::lock_guard lock(mutex_);

        auto it = clients_.find(std::string(uuid));

        if (it == clients_.end())
            return false;

        session = it->second;
    }

    session->send(std::string(message));

    return true;
}

bool websocket_hub::close(std::string_view uuid)
{
    std::shared_ptr<beauty::websocket_session> session;
    {
        std::lock_guard lock(mutex_);
        const auto it = clients_.find(std::string(uuid));
        if (it == clients_.end())
            return false;
        session = it->second;
    }
    session->close();
    return true;
}

void websocket_hub::close_all()
{
    std::vector<std::shared_ptr<beauty::websocket_session>> clients;

    {
        std::lock_guard lock(mutex_);

        clients.reserve(clients_.size());

        for (const auto &[id, session] : clients_)
            clients.push_back(session);
    }

    for (const auto &session : clients)
        session->close();
}

bool websocket_hub::contains(std::string_view uuid) const
{
    std::lock_guard lock(mutex_);

    return clients_.contains(std::string(uuid));
}

std::size_t websocket_hub::size() const
{
    std::lock_guard lock(mutex_);

    return clients_.size();
}

} // namespace hush
