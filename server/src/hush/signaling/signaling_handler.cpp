#include <hush/signaling/signaling_handler.hpp>

#include <beauty/websocket_session.hpp>

#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <spdlog/spdlog.h>

#include <array>
#include <optional>
#include <stdexcept>
#include <utility>

namespace hush
{

namespace
{

namespace json = boost::json;

constexpr std::size_t max_message_size = 16 * 1024;

constexpr std::array capabilities{
    std::pair{"video", device_capability::video},
    std::pair{"audio_input", device_capability::audio_input},
    std::pair{"audio_output", device_capability::audio_output},
    std::pair{"motion_detection", device_capability::motion_detection},
    std::pair{"person_detection", device_capability::person_detection},
    std::pair{"night_vision", device_capability::night_vision},
    std::pair{"doorbell_button", device_capability::doorbell_button},
    std::pair{"battery_status", device_capability::battery_status},
    std::pair{"pan_tilt_zoom", device_capability::pan_tilt_zoom}};

std::string require_string(const json::object &message, std::string_view key, std::size_t max_size)
{
    const auto *value = message.if_contains(key);

    if (!value || !value->is_string())
        throw std::invalid_argument("Missing or invalid field: " + std::string(key));

    const auto &str = value->as_string();

    if (str.empty() || str.size() > max_size)
        throw std::invalid_argument("Invalid field length: " + std::string(key));

    return std::string(str.data(), str.size());
}

device_type parse_device_type(std::string_view value)
{
    if (value == "doorbell")
        return device_type::doorbell;

    if (value == "camera")
        return device_type::camera;

    throw std::invalid_argument("Unsupported device type");
}

device_capability parse_capability(std::string_view value)
{
    for (const auto &[name, capability] : capabilities)
    {
        if (value == name)
            return capability;
    }

    throw std::invalid_argument("Unsupported device capability");
}

json::object serialize_device(const device &value)
{
    json::array supported;

    for (const auto &[name, capability] : capabilities)
    {
        if (value.supports(capability))
            supported.emplace_back(name);
    }

    return {{"device_id", value.id},
            {"name", value.name},
            {"device_type", value.type == device_type::doorbell ? "doorbell" : "camera"},
            {"capabilities", std::move(supported)}};
}

std::string generate_session_id()
{
    return boost::uuids::to_string(boost::uuids::random_generator{}());
}

} // namespace

signaling_handler::signaling_handler(websocket_hub &hub, device_registry &devices,
                                     stream_manager &streams,
                                     auth::credential_repository &credentials)
    : hub_(hub), devices_(devices), streams_(streams), credentials_(credentials)
{
}

std::string_view signaling_handler::failure_reason(connection_health &health,
                                                   std::chrono::steady_clock::time_point created_at,
                                                   bool open, bool closed,
                                                   rtc::PeerConnection::State state)
{
    using state_type = rtc::PeerConnection::State;
    const auto now   = std::chrono::steady_clock::now();

    if (closed || state == state_type::Failed || state == state_type::Closed)
        return "media_connection_failed";

    if (open && state == state_type::Connected)
    {
        health.established = true;
        health.unavailable_since.reset();
        return {};
    }

    if (!health.established)
    {
        if (now - created_at >= std::chrono::seconds(30))
            return "negotiation_timeout";
        return {};
    }

    if (!health.unavailable_since)
        health.unavailable_since = now;

    if (now - *health.unavailable_since >= std::chrono::seconds(10))
        return "media_connection_timeout";

    return {};
}

void signaling_handler::shutdown()
{
    {
        std::lock_guard lock(mutex_);

        if (shutting_down_)
            return;

        shutting_down_ = true;

        spdlog::info("Closing {} publishers and {} subscribers", streams_.publisher_count(),
                     streams_.size());

        for (const auto &publisher : streams_.publishers())
            remove_publisher(publisher, "server_shutdown");

        for (const auto &session : streams_.sessions())
            remove_stream(session, "server_shutdown");

        for (const auto &[id, request] : recovery_)
            send(request.viewer_connection_id, {{"type", "stream_stopped"},
                 {"stream_id", id}, {"reason", "server_shutdown"}});
        recovery_.clear();
        recovery_attempts_.clear();
        publisher_health_.clear();
        subscriber_health_.clear();
    }

    hub_.close_all();
}

void signaling_handler::close_connection(const std::string &connection_id)
{
    if (auto it = heartbeats_.find(connection_id); it != heartbeats_.end())
        it->second.closing = true;
    hub_.close(connection_id);
}

bool signaling_handler::active(const std::string &connection_id)
{
    const auto heartbeat = heartbeats_.find(connection_id);
    const auto identity  = principals_.find(connection_id);
    if (heartbeat == heartbeats_.end() || heartbeat->second.closing ||
        identity == principals_.end())
        return false;
    try
    {
        if (credentials_.is_credential_active(identity->second.token_hash))
            return true;
    }
    catch (const std::exception &)
    {
        spdlog::error("Credential status check failed");
    }
    close_connection(connection_id);
    return false;
}

std::optional<auth::principal> signaling_handler::authenticate(const std::string &connection_id,
                                                               const json::object &message,
                                                               auth::principal_type type)
{
    const auto *token = message.if_contains("token");
    if (token && token->is_string())
    {
        const auto &value = token->as_string();
        auto identity     = credentials_.authenticate(std::string_view(value.data(), value.size()));
        if (identity && identity->type == type)
            return identity;
    }
    spdlog::warn("Authentication rejected: {}", connection_id);
    close_connection(connection_id);
    return std::nullopt;
}

void signaling_handler::maintain_sessions()
{
    std::lock_guard lock(mutex_);

    if (shutting_down_)
        return;

    const auto now = std::chrono::steady_clock::now();
    for (auto &[id, heartbeat] : heartbeats_)
    {
        if (heartbeat.closing)
            continue;
        if (!principals_.contains(id))
        {
            if (now - heartbeat.connected_at >= std::chrono::seconds(10))
                close_connection(id);
            continue;
        }
        if (!active(id))
            continue;
        if (now - heartbeat.last_pong >= std::chrono::seconds(30))
        {
            spdlog::warn("Signaling heartbeat timed out: {}", id);
            hub_.close(id);
            heartbeat.closing = true;
            continue;
        }
        if (now - heartbeat.last_ping >= std::chrono::seconds(10))
        {
            heartbeat.nonce     = generate_session_id();
            heartbeat.last_ping = now;
            send(id, {{"type", "ping"}, {"nonce", heartbeat.nonce}});
        }
    }

    for (const auto &publisher : streams_.publishers())
    {
        if (!active(publisher.device_connection_id))
        {
            remove_publisher(publisher, "credential_inactive");
            continue;
        }
        if (streams_.find_by_publisher(publisher.id).empty())
        {
            remove_publisher(publisher, "no_viewers");
            continue;
        }

        const auto reason = failure_reason(publisher_health_[publisher.id], publisher.created_at,
                                           publisher.media->is_publisher_open(),
                                           publisher.media->is_publisher_closed(),
                                           publisher.media->publisher_connection_state());

        if (!reason.empty())
            recover_publisher(publisher, reason);
    }

    for (const auto &session : streams_.sessions())
    {
        if (!active(session.viewer_connection_id))
        {
            remove_stream(session, "credential_inactive");
            continue;
        }
        bool permitted = false;
        try
        {
            permitted = credentials_.has_access(principals_.at(session.viewer_connection_id).id,
                                                session.device_id);
        }
        catch (const std::exception &)
        {
            spdlog::error("Permission status check failed");
        }
        if (!permitted)
        {
            remove_stream(session, "access_revoked");
            continue;
        }
        const auto publisher  = streams_.find_publisher(session.publisher_id);
        const auto subscriber = publisher ? publisher->media->find_subscriber(session.id) : nullptr;

        if (!subscriber)
        {
            remove_stream(session, "orphaned_session");
            continue;
        }

        const auto reason = failure_reason(subscriber_health_[session.id], session.created_at,
                                           subscriber->is_open(), subscriber->is_closed(),
                                           subscriber->connection_state());

        if (!reason.empty())
            remove_stream(session, reason);
        else if (subscriber->is_open() && publisher->media->is_publisher_open() &&
                 publisher->media->publisher_connection_state() == rtc::PeerConnection::State::Connected &&
                 now - publisher->created_at >= std::chrono::seconds(10))
            recovery_attempts_.erase(session.id);
    }
    maintain_recovery();
}

void signaling_handler::on_connect(const beauty::ws_context &ctx)
{
    std::lock_guard lock(mutex_);

    if (shutting_down_)
    {
        if (auto session = ctx.ws_session.lock())
            session->close();

        return;
    }

    if (!hub_.add(ctx))
    {
        spdlog::error("Failed to register connection: {}", ctx.uuid);
        return;
    }

    spdlog::info("WebSocket connected: {} ({} clients)", ctx.uuid, hub_.size());

    heartbeats_.try_emplace(ctx.uuid);
    send(ctx.uuid, {{"type", "connected"}});
}

void signaling_handler::on_receive(const beauty::ws_context &ctx, std::string_view message)
{
    std::lock_guard lock(mutex_);

    const auto heartbeat = heartbeats_.find(ctx.uuid);
    if (shutting_down_ || heartbeat == heartbeats_.end() || heartbeat->second.closing)
        return;

    if (!principals_.contains(ctx.uuid) &&
        std::chrono::steady_clock::now() - heartbeat->second.connected_at >=
            std::chrono::seconds(10))
    {
        close_connection(ctx.uuid);
        return;
    }
    if (principals_.contains(ctx.uuid) && !active(ctx.uuid))
        return;

    if (message.size() > max_message_size)
    {
        send_error(ctx.uuid, "message_too_large", "Message exceeds maximum size");
        return;
    }

    try
    {
        boost::system::error_code error;

        auto value = json::parse(message, error);

        if (error || !value.is_object())
        {
            send_error(ctx.uuid, "invalid_json", "Expected a JSON object");
            return;
        }

        const auto &object = value.as_object();
        const auto type    = require_string(object, "type", 64);

        const bool registration = type == "register_device" || type == "register_viewer";
        if (!principals_.contains(ctx.uuid) && !registration)
        {
            close_connection(ctx.uuid);
            return;
        }
        if (principals_.contains(ctx.uuid) && registration)
        {
            send_error(ctx.uuid, "already_registered", "Connection already registered");
            return;
        }

        if (type == "pong")
        {
            const auto nonce = require_string(object, "nonce", 128);
            if (!heartbeat->second.nonce.empty() && nonce == heartbeat->second.nonce)
            {
                heartbeat->second.last_pong = std::chrono::steady_clock::now();
                heartbeat->second.nonce.clear();
                spdlog::debug("Signaling heartbeat acknowledged: {}", ctx.uuid);
            }
        }
        else if (type == "register_device")
            register_device(ctx.uuid, object);
        else if (type == "register_viewer")
            register_viewer(ctx.uuid, object);
        else if (type == "list_devices")
            list_devices(ctx.uuid);
        else if (type == "start_stream")
            start_stream(ctx.uuid, object);
        else if (type == "publisher_offer")
            handle_offer(ctx.uuid, object);
        else if (type == "subscriber_answer")
            handle_answer(ctx.uuid, object);
        else if (type == "stop_stream")
            stop_stream(ctx.uuid, object);
        else
            send_error(ctx.uuid, "unknown_message", "Unsupported message type");
    }
    catch (const std::invalid_argument &error)
    {
        send_error(ctx.uuid, "invalid_message", error.what());
    }
    catch (const std::exception &error)
    {
        spdlog::error("Signaling error for {}: {}", ctx.uuid, error.what());

        send_error(ctx.uuid, "internal_error", "Internal signaling error");
    }
}

void signaling_handler::register_device(const std::string &connection_id,
                                        const json::object &message)
{
    auto identity = authenticate(connection_id, message, auth::principal_type::device);
    if (!identity)
        return;

    if (require_string(message, "device_id", 128) != identity->id)
    {
        close_connection(connection_id);
        return;
    }

    device value;
    value.id            = identity->id;
    value.name          = identity->name;
    value.connection_id = connection_id;

    value.type = parse_device_type(require_string(message, "device_type", 32));

    const auto *supported = message.if_contains("capabilities");

    if (!supported || !supported->is_array())
        throw std::invalid_argument("Expected capabilities array");

    if (supported->as_array().size() > capabilities.size())
        throw std::invalid_argument("Too many capabilities");

    for (const auto &capability : supported->as_array())
    {
        if (!capability.is_string())
            throw std::invalid_argument("Invalid capability");

        const auto &name = capability.as_string();

        value.capabilities.insert(parse_capability(std::string_view(name.data(), name.size())));
    }

    const auto device_id = value.id;

    if (!devices_.add(std::move(value)))
    {
        send_error(connection_id, "device_already_registered", "Device is already registered");
        return;
    }

    principals_.emplace(connection_id, std::move(*identity));
    spdlog::info("Device registered: {}", device_id);

    send(connection_id, {{"type", "device_registered"}, {"device_id", device_id}});
}

void signaling_handler::register_viewer(const std::string &connection_id,
                                        const json::object &message)
{
    auto identity = authenticate(connection_id, message, auth::principal_type::viewer);
    if (!identity)
        return;
    principals_.emplace(connection_id, std::move(*identity));
    send(connection_id, {{"type", "viewer_registered"}});
    spdlog::info("Viewer registered: {}", connection_id);
}

void signaling_handler::list_devices(const std::string &connection_id)
{
    if (principals_.at(connection_id).type != auth::principal_type::viewer)
    {
        send_error(connection_id, "not_a_viewer", "Viewer registration required");
        return;
    }

    json::array result;

    for (const auto &value : devices_.list())
        if (active(value.connection_id) &&
            credentials_.has_access(principals_.at(connection_id).id, value.id))
            result.emplace_back(serialize_device(value));

    send(connection_id, {{"type", "device_list"}, {"devices", std::move(result)}});
}

void signaling_handler::start_stream(const std::string &connection_id, const json::object &message,
                                     unsigned recovery_attempt)
{
    if (principals_.at(connection_id).type != auth::principal_type::viewer)
    {
        send_error(connection_id, "not_a_viewer", "Viewer registration required");
        return;
    }

    const auto device_id = require_string(message, "device_id", 128);
    if (!recovery_attempt)
        for (const auto &[id, request] : recovery_)
            if (request.viewer_connection_id == connection_id && request.device_id == device_id)
            {
                send_error(connection_id, "recovery_pending", "Recovery already pending");
                return;
            }

    if (!credentials_.has_access(principals_.at(connection_id).id, device_id))
    {
        send_error(connection_id, "access_denied", "Device access denied");
        return;
    }
    const auto value = devices_.find(device_id);

    if (!value || !active(value->connection_id) || !hub_.contains(value->connection_id))
    {
        send_error(connection_id, "device_offline", "Requested device is unavailable");
        return;
    }

    if (!value->supports(device_capability::video))
    {
        send_error(connection_id, "unsupported_capability", "Device does not support video");
        return;
    }

    auto publisher           = streams_.find_publisher_by_device(device_id);
    const bool new_publisher = !publisher.has_value();

    if (new_publisher)
    {
        publisher_session upstream;

        upstream.id                   = generate_session_id();
        upstream.device_id            = device_id;
        upstream.device_connection_id = value->connection_id;

        upstream.media = std::make_shared<media_stream>(
            [hub = &hub_, publisher_id = upstream.id,
             device_connection_id = upstream.device_connection_id](std::string sdp)
            {
                hub->send(device_connection_id,
                          json::serialize(json::object{{"type", "publisher_answer"},
                                                       {"publisher_id", publisher_id},
                                                       {"sdp", std::move(sdp)}}));
            });

        if (!streams_.add_publisher(upstream))
        {
            send_error(connection_id, "publisher_creation_failed", "Could not create publisher");
            return;
        }

        publisher = std::move(upstream);
    }

    stream_session session;

    session.id                   = generate_session_id();
    session.publisher_id         = publisher->id;
    session.device_id            = device_id;
    session.device_connection_id = value->connection_id;
    session.viewer_connection_id = connection_id;
    session.state                = stream_state::awaiting_answer;

    if (!streams_.add(session))
    {
        if (new_publisher)
            remove_publisher(*publisher, "session_creation_failed");

        send_error(connection_id, "session_creation_failed", "Could not create subscriber session");
        return;
    }

    try
    {
        auto subscriber = publisher->media->add_subscriber(
            session.id,
            [hub = &hub_, stream_id = session.id,
             viewer_connection_id = connection_id](std::string sdp)
            {
                hub->send(viewer_connection_id,
                          json::serialize(json::object{{"type", "subscriber_offer"},
                                                       {"stream_id", stream_id},
                                                       {"sdp", std::move(sdp)}}));
            });

        if (recovery_attempt)
            recovery_attempts_[session.id] = recovery_attempt;

        send(connection_id,
             {{"type", "stream_created"}, {"stream_id", session.id}, {"device_id", device_id}});

        subscriber->start();

        if (new_publisher)
        {
            send(publisher->device_connection_id,
                 {{"type", "start_stream"}, {"publisher_id", publisher->id}});

            spdlog::info("Publisher created: {} device={}", publisher->id, device_id);
        }

        spdlog::info("Subscriber created: {} publisher={}", session.id, publisher->id);
    }
    catch (...)
    {
        remove_stream(session, "negotiation_failed");
        throw;
    }
}

void signaling_handler::handle_offer(const std::string &connection_id, const json::object &message)
{
    const auto publisher_id = require_string(message, "publisher_id", 128);

    const auto sdp = require_string(message, "sdp", max_message_size);

    const auto publisher = streams_.find_publisher(publisher_id);

    if (!publisher || publisher->device_connection_id != connection_id)
    {
        send_error(connection_id, "invalid_publisher", "Unknown or unauthorized publisher");
        return;
    }

    if (!streams_.transition_publisher(publisher_id, publisher_state::awaiting_offer,
                                       publisher_state::negotiating))
    {
        send_error(connection_id, "invalid_publisher_state", "Publisher is not awaiting an offer");
        return;
    }

    try
    {
        publisher->media->set_publisher_description(sdp);

        streams_.transition_publisher(publisher_id, publisher_state::negotiating,
                                      publisher_state::negotiated);

        spdlog::info("Publisher SDP accepted: {}", publisher_id);
    }
    catch (...)
    {
        recover_publisher(*publisher, "negotiation_failed");
        throw;
    }
}

void signaling_handler::handle_answer(const std::string &connection_id, const json::object &message)
{
    const auto stream_id = require_string(message, "stream_id", 128);

    const auto sdp = require_string(message, "sdp", max_message_size);

    const auto session = streams_.find(stream_id);

    if (!session || session->viewer_connection_id != connection_id)
    {
        send_error(connection_id, "invalid_session", "Unknown or unauthorized subscriber");
        return;
    }

    if (!credentials_.has_access(principals_.at(connection_id).id, session->device_id) ||
        !active(session->device_connection_id))
    {
        remove_stream(*session, "access_revoked");
        return;
    }
    const auto publisher = streams_.find_publisher(session->publisher_id);

    if (!publisher)
    {
        send_error(connection_id, "invalid_publisher", "Publisher no longer exists");
        return;
    }

    if (!streams_.transition(stream_id, stream_state::awaiting_answer, stream_state::negotiated))
    {
        send_error(connection_id, "invalid_stream_state", "Subscriber is not awaiting an answer");
        return;
    }

    try
    {
        const auto subscriber = publisher->media->find_subscriber(stream_id);

        if (!subscriber)
            throw std::runtime_error("Subscriber no longer exists");

        subscriber->set_remote_description(sdp);

        spdlog::info("Subscriber SDP accepted: {}", stream_id);
    }
    catch (...)
    {
        remove_stream(*session, "negotiation_failed");
        throw;
    }
}

void signaling_handler::stop_stream(const std::string &connection_id, const json::object &message)
{
    if (devices_.find_by_connection(connection_id))
    {
        const auto publisher_id = require_string(message, "publisher_id", 128);

        const auto publisher = streams_.find_publisher(publisher_id);

        if (!publisher || publisher->device_connection_id != connection_id)
        {
            send_error(connection_id, "invalid_publisher", "Unknown or unauthorized publisher");
            return;
        }

        recover_publisher(*publisher, "device_stopped");
        return;
    }

    const auto stream_id = require_string(message, "stream_id", 128);

    if (auto it = recovery_.find(stream_id); it != recovery_.end() &&
        it->second.viewer_connection_id == connection_id)
    {
        recovery_.erase(it);
        send(connection_id, {{"type", "stream_stopped"}, {"stream_id", stream_id},
                             {"reason", "requested"}});
        return;
    }

    const auto session = streams_.find(stream_id);

    if (!session || session->viewer_connection_id != connection_id)
    {
        send_error(connection_id, "invalid_session", "Unknown or unauthorized subscriber");
        return;
    }

    remove_stream(*session, "requested");
}

void signaling_handler::on_disconnect(const beauty::ws_context &ctx)
{
    std::lock_guard lock(mutex_);

    for (auto it = recovery_.begin(); it != recovery_.end();)
        if (it->second.viewer_connection_id == ctx.uuid)
            it = recovery_.erase(it);
        else
            ++it;

    heartbeats_.erase(ctx.uuid);
    hub_.remove(ctx);
    principals_.erase(ctx.uuid);

    const auto removed_device = devices_.remove_by_connection(ctx.uuid);

    if (removed_device)
    {
        const auto publisher = streams_.find_publisher_by_device(removed_device->id);

        if (publisher)
            remove_publisher(*publisher, "device_disconnected");

        spdlog::info("Device disconnected: {}", removed_device->id);
    }

    const auto sessions = streams_.find_by_viewer(ctx.uuid);

    for (const auto &session : sessions)
        remove_stream(session, "viewer_disconnected");

    spdlog::info("WebSocket disconnected: {} ({} clients)", ctx.uuid, hub_.size());
}

void signaling_handler::send(const std::string &connection_id, const json::object &message)
{
    if (!hub_.send(connection_id, json::serialize(message)))
    {
        spdlog::warn("Signaling recipient unavailable: {}", connection_id);
    }
}

void signaling_handler::send_error(const std::string &connection_id, std::string_view code,
                                   std::string_view message)
{
    send(connection_id,
         {{"type", "error"}, {"code", std::string(code)}, {"message", std::string(message)}});
}

void signaling_handler::remove_stream(const stream_session &session, std::string_view reason)
{
    if (!streams_.remove(session.id))
        return;

    subscriber_health_.erase(session.id);
    recovery_attempts_.erase(session.id);
    spdlog::info("Subscriber cleanup: {} reason={}", session.id, reason);

    const auto publisher = streams_.find_publisher(session.publisher_id);

    if (publisher)
        publisher->media->remove_subscriber(session.id);

    send(session.viewer_connection_id,
         {{"type", "stream_stopped"}, {"stream_id", session.id}, {"reason", std::string(reason)}});

    spdlog::info("Subscriber removed: {}", session.id);

    if (publisher && streams_.find_by_publisher(publisher->id).empty())
    {
        remove_publisher(*publisher, "no_viewers");
    }
}

void signaling_handler::recover_publisher(const publisher_session &publisher,
                                          std::string_view reason)
{
    if (!streams_.find_publisher(publisher.id))
        return;
    if (shutting_down_ || !active(publisher.device_connection_id))
    {
        remove_publisher(publisher, reason);
        return;
    }

    for (const auto &session : streams_.find_by_publisher(publisher.id))
    {
        const auto attempt = recovery_attempts_.contains(session.id)
                                 ? recovery_attempts_.at(session.id) : 0u;
        bool permitted = false;
        try
        {
            permitted = active(session.viewer_connection_id) &&
                credentials_.has_access(principals_.at(session.viewer_connection_id).id,
                                        session.device_id);
        }
        catch (const std::exception &)
        {
            spdlog::error("Recovery permission check failed");
        }
        if (!permitted || attempt >= 3)
            continue;

        recovery_request request{session.device_id, session.viewer_connection_id,
                                 session.id, attempt + 1,
                                 std::chrono::steady_clock::now() +
                                     std::chrono::seconds(1u << attempt)};
        recovery_.emplace(session.id, std::move(request));
        spdlog::info("Recovery scheduled: {} attempt={}", session.id, attempt + 1);
    }
    remove_publisher(publisher, reason);
}

void signaling_handler::maintain_recovery()
{
    const auto now = std::chrono::steady_clock::now();
    for (auto it = recovery_.begin(); it != recovery_.end();)
    {
        const auto &request = it->second;
        bool permitted = false;
        try
        {
            permitted = active(request.viewer_connection_id) &&
                credentials_.has_access(principals_.at(request.viewer_connection_id).id,
                                        request.device_id);
        }
        catch (const std::exception &)
        {
            spdlog::error("Recovery permission check failed");
        }
        const auto device = devices_.find(request.device_id);
        if (!permitted || !device || !active(device->connection_id))
        {
            send(request.viewer_connection_id, {{"type", "stream_stopped"},
                 {"stream_id", request.stream_id}, {"reason", "recovery_cancelled"}});
            it = recovery_.erase(it);
            continue;
        }
        if (now < request.due)
        {
            ++it;
            continue;
        }
        auto next = std::move(it->second);
        it = recovery_.erase(it);
        try
        {
            start_stream(next.viewer_connection_id, {{"device_id", next.device_id}},
                         next.attempts);
        }
        catch (const std::exception &error)
        {
            spdlog::warn("Recovery failed: {}", error.what());
            send(next.viewer_connection_id, {{"type", "stream_stopped"},
                 {"stream_id", next.stream_id}, {"reason", "recovery_failed"}});
        }
    }
}

void signaling_handler::remove_publisher(const publisher_session &publisher,
                                         std::string_view reason)
{
    const auto sessions = streams_.find_by_publisher(publisher.id);

    for (const auto &session : sessions)
    {
        streams_.remove(session.id);
        subscriber_health_.erase(session.id);
        recovery_attempts_.erase(session.id);

        send(session.viewer_connection_id, {{"type", recovery_.contains(session.id) ? "stream_recovering" : "stream_stopped"},
                                            {"stream_id", session.id},
                                            {"reason", std::string(reason)}});
    }

    if (!streams_.remove_publisher(publisher.id))
        return;

    publisher_health_.erase(publisher.id);
    publisher.media->close();

    if (hub_.contains(publisher.device_connection_id))
    {
        send(publisher.device_connection_id, {{"type", "stop_stream"},
                                              {"publisher_id", publisher.id},
                                              {"reason", std::string(reason)}});
    }

    spdlog::info("Publisher removed: {} reason={}", publisher.id, reason);
}

} // namespace hush
