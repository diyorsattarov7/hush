#include <hush/streaming/stream_manager.hpp>

#include <utility>

namespace hush
{

bool stream_manager::add(stream_session session)
{
    if (session.id.empty() || session.device_id.empty() || session.device_connection_id.empty() ||
        session.viewer_connection_id.empty() ||
        session.device_connection_id == session.viewer_connection_id ||
        session.state != stream_state::awaiting_offer)
        return false;

    std::lock_guard lock(mutex_);

    auto id = session.id;

    return sessions_.try_emplace(std::move(id), std::move(session)).second;
}

std::optional<stream_session> stream_manager::find(std::string_view session_id) const
{
    std::lock_guard lock(mutex_);

    auto it = sessions_.find(std::string(session_id));

    if (it == sessions_.end())
        return std::nullopt;

    return it->second;
}

std::optional<stream_session> stream_manager::remove(std::string_view session_id)
{
    std::lock_guard lock(mutex_);

    auto it = sessions_.find(std::string(session_id));

    if (it == sessions_.end())
        return std::nullopt;

    auto session = std::move(it->second);

    sessions_.erase(it);

    return session;
}

std::vector<stream_session> stream_manager::remove_by_connection(std::string_view connection_id)
{
    std::lock_guard lock(mutex_);

    std::vector<stream_session> result;

    for (auto it = sessions_.begin(); it != sessions_.end();)
    {
        const auto &session = it->second;

        if (session.device_connection_id == connection_id ||
            session.viewer_connection_id == connection_id)
        {
            result.push_back(std::move(it->second));

            it = sessions_.erase(it);
        }
        else
        {
            ++it;
        }
    }

    return result;
}

std::vector<stream_session> stream_manager::find_by_device(std::string_view device_id) const
{
    std::lock_guard lock(mutex_);

    std::vector<stream_session> result;

    for (const auto &entry : sessions_)
    {
        if (entry.second.device_id == device_id)
            result.push_back(entry.second);
    }

    return result;
}

std::vector<stream_session> stream_manager::find_by_viewer(std::string_view connection_id) const
{
    std::lock_guard lock(mutex_);

    std::vector<stream_session> result;

    for (const auto &entry : sessions_)
    {
        if (entry.second.viewer_connection_id == connection_id)
            result.push_back(entry.second);
    }

    return result;
}

bool stream_manager::transition(std::string_view session_id, stream_state expected,
                                stream_state next)
{
    const bool valid =
        (expected == stream_state::awaiting_offer && next == stream_state::awaiting_answer) ||
        (expected == stream_state::awaiting_answer && next == stream_state::negotiated);

    if (!valid)
        return false;

    std::lock_guard lock(mutex_);

    auto it = sessions_.find(std::string(session_id));

    if (it == sessions_.end() || it->second.state != expected)
        return false;

    it->second.state = next;

    return true;
}

std::size_t stream_manager::size() const
{
    std::lock_guard lock(mutex_);

    return sessions_.size();
}

} // namespace hush
