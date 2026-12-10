#ifndef HUSH_WEBSOCKET_ROUTES_HPP
#define HUSH_WEBSOCKET_ROUTES_HPP

#include <hush/websocket/websocket_hub.hpp>

#include <beauty/server.hpp>

void add_websocket_routes(beauty::server &server, websocket_hub &hub);

#endif
