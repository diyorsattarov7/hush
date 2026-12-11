#ifndef HUSH_SIGNALING_HANDLER_HPP
#define HUSH_SIGNALING_HANDLER_HPP

#include <hush/devices/device_registry.hpp>
#include <hush/streaming/stream_manager.hpp>
#include <hush/websocket/websocket_hub.hpp>

#include <boost/json.hpp>

#include <mutex>
#include <string>
#include <string_view>
#include <unordered_set>

namespace hush
{

class signaling_handler
{
public:
    signaling_handler(websocket_hub &hub, device_registry &devices, stream_manager &streams);

    void on_connect(const beauty::ws_context &ctx);

    void on_receive(const beauty::ws_context &ctx, std::string_view message);

    void on_disconnect(const beauty::ws_context &ctx);

private:
    void register_device(const std::string &connection_id, const boost::json::object &message);

    void register_viewer(const std::string &connection_id);

    void list_devices(const std::string &connection_id);

    void start_stream(const std::string &connection_id, const boost::json::object &message);

    void handle_offer(const std::string &connection_id, const boost::json::object &message);

    void handle_answer(const std::string &connection_id, const boost::json::object &message);

    void stop_stream(const std::string &connection_id, const boost::json::object &message);

    void send(const std::string &connection_id, const boost::json::object &message);

    void send_error(const std::string &connection_id, std::string_view code,
                    std::string_view message);

    void remove_stream(const stream_session &session, std::string_view reason);

    void remove_publisher(const publisher_session &publisher, std::string_view reason);

    websocket_hub &hub_;
    device_registry &devices_;
    stream_manager &streams_;

    std::mutex mutex_;

    std::unordered_set<std::string> viewers_;
};

} // namespace hush

#endif
