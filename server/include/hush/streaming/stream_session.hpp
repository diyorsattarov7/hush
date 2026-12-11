#ifndef HUSH_STREAM_SESSION_HPP
#define HUSH_STREAM_SESSION_HPP

#include <chrono>
#include <string>

namespace hush
{

enum class stream_state
{
    awaiting_offer,
    awaiting_answer,
    negotiated
};

struct stream_session
{
    std::string id;
    std::string publisher_id;
    std::string device_id;
    std::string device_connection_id;
    std::string viewer_connection_id;

    stream_state state = stream_state::awaiting_offer;

    std::chrono::steady_clock::time_point created_at = std::chrono::steady_clock::now();
};

} // namespace hush

#endif
