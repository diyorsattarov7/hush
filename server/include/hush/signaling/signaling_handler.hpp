#ifndef HUSH_SIGNALING_HANDLER_HPP
#define HUSH_SIGNALING_HANDLER_HPP

#include <hush/auth/credential_repository.hpp>
#include <hush/devices/device_registry.hpp>
#include <hush/streaming/stream_manager.hpp>
#include <hush/websocket/websocket_hub.hpp>

#include <boost/json.hpp>

#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace hush
{

class signaling_handler
{
public:
    signaling_handler(websocket_hub &hub, device_registry &devices, stream_manager &streams,
                      auth::credential_repository &credentials);

    void maintain_sessions();

    void shutdown();

    void on_connect(const beauty::ws_context &ctx);

    void on_receive(const beauty::ws_context &ctx, std::string_view message);

    void on_disconnect(const beauty::ws_context &ctx);

private:
    void register_device(const std::string &connection_id, const boost::json::object &message);

    void register_viewer(const std::string &connection_id, const boost::json::object &message);

    bool active(const std::string &connection_id);
    void close_connection(const std::string &connection_id);
    std::optional<auth::principal> authenticate(const std::string &connection_id,
                                                const boost::json::object &message,
                                                auth::principal_type type);

    void list_devices(const std::string &connection_id);

    void start_stream(const std::string &connection_id, const boost::json::object &message,
                      unsigned recovery_attempt = 0);

    void handle_offer(const std::string &connection_id, const boost::json::object &message);

    void handle_answer(const std::string &connection_id, const boost::json::object &message);

    void stop_stream(const std::string &connection_id, const boost::json::object &message);

    void send(const std::string &connection_id, const boost::json::object &message);

    void send_error(const std::string &connection_id, std::string_view code,
                    std::string_view message);

    void remove_stream(const stream_session &session, std::string_view reason);

    void remove_publisher(const publisher_session &publisher, std::string_view reason);

    struct recovery_request
    {
        std::string device_id;
        std::string viewer_connection_id;
        std::string stream_id;
        unsigned attempts = 0;
        std::chrono::steady_clock::time_point due;
    };

    void recover_publisher(const publisher_session &publisher, std::string_view reason);
    void maintain_recovery();
    std::unordered_map<std::string, recovery_request> recovery_;
    std::unordered_map<std::string, unsigned> recovery_attempts_;

    websocket_hub &hub_;
    device_registry &devices_;
    stream_manager &streams_;
    auth::credential_repository &credentials_;

    std::mutex mutex_;

    bool shutting_down_ = false;

    struct heartbeat_state
    {
        std::chrono::steady_clock::time_point connected_at = std::chrono::steady_clock::now();
        std::chrono::steady_clock::time_point last_pong    = connected_at;
        std::chrono::steady_clock::time_point last_ping    = last_pong;
        std::string nonce;
        bool closing = false;
    };

    std::unordered_map<std::string, heartbeat_state> heartbeats_;

    struct connection_health
    {
        bool established = false;
        std::optional<std::chrono::steady_clock::time_point> unavailable_since;
    };

    static std::string_view failure_reason(connection_health &health,
                                           std::chrono::steady_clock::time_point created_at,
                                           bool open, bool closed,
                                           rtc::PeerConnection::State state);

    std::unordered_map<std::string, connection_health> publisher_health_;
    std::unordered_map<std::string, connection_health> subscriber_health_;

    std::unordered_map<std::string, auth::principal> principals_;
};

} // namespace hush

#endif
