#include <hush/signaling/signaling_handler.hpp>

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
                                     stream_manager &streams)
    : hub_(hub), devices_(devices), streams_(streams)
{
}

void signaling_handler::on_connect(const beauty::ws_context &ctx)
{
    std::lock_guard lock(mutex_);

    if (!hub_.add(ctx))
    {
        spdlog::error("Failed to register connection: {}", ctx.uuid);
        return;
    }

    spdlog::info("WebSocket connected: {} ({} clients)", ctx.uuid, hub_.size());

    send(ctx.uuid, {{"type", "connected"}});
}

void signaling_handler::on_receive(const beauty::ws_context &ctx, std::string_view message)
{
    std::lock_guard lock(mutex_);

    if (!hub_.contains(ctx.uuid))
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

        if (type == "register_device")
            register_device(ctx.uuid, object);
        else if (type == "register_viewer")
            register_viewer(ctx.uuid);
        else if (type == "list_devices")
            list_devices(ctx.uuid);
        else if (type == "start_stream")
            start_stream(ctx.uuid, object);
        else if (type == "offer")
            handle_offer(ctx.uuid, object);
        else if (type == "answer")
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
    if (viewers_.contains(connection_id) || devices_.find_by_connection(connection_id))
    {
        send_error(connection_id, "already_registered", "Connection already has a registered role");
        return;
    }

    device value;

    value.id            = require_string(message, "device_id", 128);
    value.name          = require_string(message, "name", 128);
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

    spdlog::info("Device registered: {}", device_id);

    send(connection_id, {{"type", "device_registered"}, {"device_id", device_id}});
}

void signaling_handler::register_viewer(const std::string &connection_id)
{
    if (devices_.find_by_connection(connection_id))
    {
        send_error(connection_id, "already_registered", "Connection is registered as a device");
        return;
    }

    viewers_.insert(connection_id);

    send(connection_id, {{"type", "viewer_registered"}});

    spdlog::info("Viewer registered: {}", connection_id);
}

void signaling_handler::list_devices(const std::string &connection_id)
{
    if (!viewers_.contains(connection_id))
    {
        send_error(connection_id, "not_a_viewer", "Viewer registration required");
        return;
    }

    json::array result;

    for (const auto &value : devices_.list())
        result.emplace_back(serialize_device(value));

    send(connection_id, {{"type", "device_list"}, {"devices", std::move(result)}});
}

void signaling_handler::start_stream(const std::string &connection_id, const json::object &message)
{
    if (!viewers_.contains(connection_id))
    {
        send_error(connection_id, "not_a_viewer", "Viewer registration required");
        return;
    }

    const auto device_id = require_string(message, "device_id", 128);

    const auto value = devices_.find(device_id);

    if (!value || !hub_.contains(value->connection_id))
    {
        send_error(connection_id, "device_offline", "Requested device is unavailable");
        return;
    }

    if (!value->supports(device_capability::video))
    {
        send_error(connection_id, "unsupported_capability", "Device does not support video");
        return;
    }

    stream_session session;

    session.id                   = generate_session_id();
    session.device_id            = device_id;
    session.device_connection_id = value->connection_id;
    session.viewer_connection_id = connection_id;

    if (!streams_.add(session))
    {
        send_error(connection_id, "session_creation_failed", "Could not create stream session");
        return;
    }

    send(connection_id,
         {{"type", "stream_created"}, {"session_id", session.id}, {"device_id", device_id}});

    send(session.device_connection_id, {{"type", "start_stream"}, {"session_id", session.id}});

    spdlog::info("Stream created: {} device={}", session.id, device_id);
}

void signaling_handler::handle_offer(const std::string &connection_id, const json::object &message)
{
    const auto session_id = require_string(message, "session_id", 128);

    const auto sdp = require_string(message, "sdp", max_message_size);

    const auto session = streams_.find(session_id);

    if (!session || session->device_connection_id != connection_id)
    {
        send_error(connection_id, "invalid_session", "Unknown or unauthorized stream session");
        return;
    }

    if (!streams_.transition(session_id, stream_state::awaiting_offer,
                             stream_state::awaiting_answer))
    {
        send_error(connection_id, "invalid_stream_state", "Session is not awaiting an offer");
        return;
    }

    send(session->viewer_connection_id,
         {{"type", "offer"}, {"session_id", session_id}, {"sdp", sdp}});
}

void signaling_handler::handle_answer(const std::string &connection_id, const json::object &message)
{
    const auto session_id = require_string(message, "session_id", 128);

    const auto sdp = require_string(message, "sdp", max_message_size);

    const auto session = streams_.find(session_id);

    if (!session || session->viewer_connection_id != connection_id)
    {
        send_error(connection_id, "invalid_session", "Unknown or unauthorized stream session");
        return;
    }

    if (!streams_.transition(session_id, stream_state::awaiting_answer, stream_state::negotiated))
    {
        send_error(connection_id, "invalid_stream_state", "Session is not awaiting an answer");
        return;
    }

    send(session->device_connection_id,
         {{"type", "answer"}, {"session_id", session_id}, {"sdp", sdp}});

    spdlog::info("Stream negotiated: {}", session_id);
}

void signaling_handler::stop_stream(const std::string &connection_id, const json::object &message)
{
    const auto session_id = require_string(message, "session_id", 128);

    const auto session = streams_.find(session_id);

    if (!session || (session->device_connection_id != connection_id &&
                     session->viewer_connection_id != connection_id))
    {
        send_error(connection_id, "invalid_session", "Unknown or unauthorized stream session");
        return;
    }

    streams_.remove(session_id);

    const json::object response{
        {"type", "stream_stopped"}, {"session_id", session_id}, {"reason", "requested"}};

    send(session->device_connection_id, response);
    send(session->viewer_connection_id, response);

    spdlog::info("Stream stopped: {}", session_id);
}

void signaling_handler::on_disconnect(const beauty::ws_context &ctx)
{
    std::lock_guard lock(mutex_);

    hub_.remove(ctx);

    viewers_.erase(ctx.uuid);

    const auto removed_device = devices_.remove_by_connection(ctx.uuid);

    const auto removed_sessions = streams_.remove_by_connection(ctx.uuid);

    for (const auto &session : removed_sessions)
    {
        const auto &other_connection = session.device_connection_id == ctx.uuid
                                           ? session.viewer_connection_id
                                           : session.device_connection_id;

        send(other_connection, {{"type", "stream_stopped"},
                                {"session_id", session.id},
                                {"reason", "peer_disconnected"}});

        spdlog::info("Stream removed: {}", session.id);
    }

    if (removed_device)
        spdlog::info("Device disconnected: {}", removed_device->id);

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

} // namespace hush
