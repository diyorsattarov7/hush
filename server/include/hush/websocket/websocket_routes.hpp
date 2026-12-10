#ifndef HUSH_WEBSOCKET_ROUTES_HPP
#define HUSH_WEBSOCKET_ROUTES_HPP

#include <hush/signaling/signaling_handler.hpp>

#include <beauty/server.hpp>

namespace hush
{

void add_websocket_routes(beauty::server &server, signaling_handler &signaling);

}

#endif
