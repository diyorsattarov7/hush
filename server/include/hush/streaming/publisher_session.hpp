#ifndef HUSH_PUBLISHER_SESSION_HPP
#define HUSH_PUBLISHER_SESSION_HPP

#include <hush/media/media_stream.hpp>

#include <chrono>
#include <memory>
#include <string>

namespace hush
{

enum class publisher_state
{
    awaiting_offer,
    negotiating,
    negotiated
};

struct publisher_session
{
    std::string id;
    std::string device_id;
    std::string device_connection_id;

    publisher_state state = publisher_state::awaiting_offer;

    std::shared_ptr<media_stream> media;

    std::chrono::steady_clock::time_point created_at = std::chrono::steady_clock::now();
};

} // namespace hush

#endif
