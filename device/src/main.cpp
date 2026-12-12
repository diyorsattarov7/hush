#include <hush/logging.hpp>
#include <hush/streaming/video_streamer.hpp>
#include <hush/video/ffmpeg_types.hpp>
#include <hush/video/video_encoder.hpp>

#ifdef HUSH_HAS_LIBCAMERA
#include <hush/camera/camera_capture.hpp>
#endif

#include <boost/json.hpp>
#include <rtc/rtc.hpp>
#include <spdlog/spdlog.h>

extern "C"
{
#include <libavutil/error.h>
#include <libavutil/mathematics.h>
}

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <deque>
#include <exception>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>

namespace
{

std::atomic<bool> shutdown_requested{false};

static_assert(std::atomic<bool>::is_always_lock_free);

void handle_signal(int) noexcept { shutdown_requested.store(true, std::memory_order_relaxed); }

std::string ffmpeg_error(int ret)
{
    char error[AV_ERROR_MAX_STRING_SIZE]{};

    av_strerror(ret, error, sizeof(error));

    return error;
}

int receive_packets(hush::video_encoder &encoder, AVPacket *pkt, hush::video_streamer &streamer,
                    AVRational time_base)
{
    while (true)
    {
        int ret = encoder.receive_packet(pkt);

        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
            break;

        if (ret < 0)
        {
            spdlog::error("Failed to receive packet: {}", ffmpeg_error(ret));
            return ret;
        }

        streamer.send_packet(pkt, time_base);

        av_packet_unref(pkt);
    }

    return 0;
}

std::string read_device_token(const char *path)
{
    struct file_descriptor
    {
        int value;
        ~file_descriptor()
        {
            if (value >= 0)
                ::close(value);
        }
        file_descriptor(const file_descriptor &)            = delete;
        file_descriptor &operator=(const file_descriptor &) = delete;
        explicit file_descriptor(int fd) : value(fd) {}
    };

    file_descriptor file(::open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    struct stat info{};
    if (file.value < 0 || ::fstat(file.value, &info) != 0 || !S_ISREG(info.st_mode) ||
        info.st_uid != ::geteuid() || (info.st_mode & 0777) != 0600)
        throw std::runtime_error(
            "Credential file must be a regular file owned by this user with mode 600");

    std::string token;
    char buffer[66];
    while (true)
    {
        const auto count = ::read(file.value, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0)
            throw std::runtime_error("Cannot read credential file");
        if (count == 0)
            break;
        token.append(buffer, static_cast<std::size_t>(count));
        if (token.size() > 65)
            throw std::runtime_error("Invalid device credential");
    }
    if (!token.empty() && token.back() == '\n')
        token.pop_back();
    if (token.size() != 64 || token.find_first_not_of("0123456789abcdef") != std::string::npos)
        throw std::runtime_error("Invalid device credential");
    return token;
}

namespace json = boost::json;

struct signaling_inbox
{
    std::mutex mutex;
    std::deque<std::string> messages;
    std::atomic<bool> disconnected{false};
    std::chrono::steady_clock::time_point last_ping = std::chrono::steady_clock::now();
};

class signaling_client
{
public:
    signaling_client(const std::string &url, const std::string &device_id, const std::string &token)
        : inbox_(std::make_shared<signaling_inbox>()), socket_(std::make_shared<rtc::WebSocket>())
    {
        std::weak_ptr<signaling_inbox> weak_inbox = inbox_;
        std::weak_ptr<rtc::WebSocket> weak_socket = socket_;
        socket_->onOpen(
            [weak_socket, device_id, token]
            {
                if (auto socket = weak_socket.lock())
                {
                    try
                    {
                        socket->send(
                            json::serialize(json::object{{"type", "register_device"},
                                                         {"device_id", device_id},
                                                         {"token", token},
                                                         {"device_type", "doorbell"},
                                                         {"capabilities", json::array{"video"}}}));
                    }
                    catch (const std::exception &e)
                    {
                        spdlog::error("Registration send failed: {}", e.what());
                        socket->close();
                    }
                }
            });
        socket_->onClosed(
            [weak_inbox]
            {
                if (auto inbox = weak_inbox.lock())
                    inbox->disconnected = true;
            });
        socket_->onError(
            [weak_inbox](std::string error)
            {
                spdlog::error("WebSocket: {}", error);
                if (auto inbox = weak_inbox.lock())
                    inbox->disconnected = true;
            });
        socket_->onMessage(
            [weak_inbox, weak_socket](rtc::message_variant message)
            {
                auto inbox = weak_inbox.lock();
                auto *text = std::get_if<std::string>(&message);
                if (!inbox || !text)
                    return;
                try
                {
                    if (text->size() > 65536)
                    {
                        inbox->disconnected = true;
                        return;
                    }
                    const auto object = json::parse(*text).as_object();
                    const auto *type  = object.if_contains("type");
                    if (type && type->is_string() && type->as_string() == "ping")
                    {
                        const auto &nonce = object.at("nonce").as_string();
                        if (nonce.empty() || nonce.size() > 128)
                            throw std::runtime_error("Invalid heartbeat nonce");
                        if (auto socket = weak_socket.lock(); socket && socket->isOpen())
                        {
                            socket->send(
                                json::serialize(json::object{{"type", "pong"}, {"nonce", nonce}}));
                            std::lock_guard lock(inbox->mutex);
                            inbox->last_ping = std::chrono::steady_clock::now();
                        }
                        return;
                    }
                }
                catch (const std::exception &error)
                {
                    spdlog::warn("Invalid signaling message: {}", error.what());
                    inbox->disconnected = true;
                    return;
                }
                std::lock_guard lock(inbox->mutex);
                if (inbox->messages.size() >= 256 || text->size() > 65536)
                {
                    inbox->disconnected = true;
                    return;
                }
                inbox->messages.push_back(std::move(*text));
            });
        socket_->open(url);
    }

    ~signaling_client()
    {
        try
        {
            socket_->close();
        }
        catch (...)
        {
        }
    }

    signaling_client(const signaling_client &)            = delete;
    signaling_client &operator=(const signaling_client &) = delete;

    bool disconnected() const
    {
        if (inbox_->disconnected.load())
            return true;
        std::lock_guard lock(inbox_->mutex);
        if (std::chrono::steady_clock::now() - inbox_->last_ping >= std::chrono::seconds(30))
        {
            spdlog::warn("Server heartbeat timed out");
            inbox_->disconnected = true;
            return true;
        }
        return false;
    }

    std::optional<json::object> next()
    {
        std::string text;
        {
            std::lock_guard lock(inbox_->mutex);
            if (inbox_->messages.empty())
                return std::nullopt;
            text = std::move(inbox_->messages.front());
            inbox_->messages.pop_front();
        }
        return json::parse(text).as_object();
    }

    void send(const json::object &message)
    {
        if (!socket_->isOpen())
            throw std::runtime_error("Signaling socket is not open");
        socket_->send(json::serialize(message));
    }

    hush::video_streamer::description_callback offer_callback(std::string publisher_id)
    {
        std::weak_ptr<rtc::WebSocket> weak_socket = socket_;
        return [weak_socket, publisher_id = std::move(publisher_id)](std::string sdp)
        {
            if (auto socket = weak_socket.lock(); socket && socket->isOpen())
                socket->send(json::serialize(json::object{{"type", "publisher_offer"},
                                                          {"publisher_id", publisher_id},
                                                          {"sdp", std::move(sdp)}}));
        };
    }

private:
    std::shared_ptr<signaling_inbox> inbox_;
    std::shared_ptr<rtc::WebSocket> socket_;
};

std::string field(const json::object &message, const char *key)
{
    const auto &value = message.at(key).as_string();
    return std::string(value.data(), value.size());
}

void embed_timestamp(AVFrame *frame)
{
    constexpr int block_size = 16;
    constexpr int bit_count  = 48;
    constexpr int origin_x   = 16;
    constexpr int origin_y   = 16;

    const auto now = std::chrono::system_clock::now();

    const auto timestamp = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());

    for (int bit = 0; bit < bit_count; bit++)
    {
        const bool value = (timestamp >> (bit_count - 1 - bit)) & 1ULL;

        const int block_x = origin_x + bit * block_size;

        for (int y = origin_y; y < origin_y + block_size; y++)
        {
            std::memset(frame->data[0] + y * frame->linesize[0] + block_x, value ? 235 : 16,
                        block_size);
        }
    }

    for (int plane = 1; plane <= 2; plane++)
    {
        for (int y = origin_y / 2; y < (origin_y + block_size) / 2; y++)
        {
            std::memset(frame->data[plane] + y * frame->linesize[plane] + origin_x / 2, 128,
                        bit_count * block_size / 2);
        }
    }
}
int run_stream(signaling_client &client, const std::string &publisher_id,
               const std::string &codec_name, bool measure_latency)
{
    bool stopped  = false;
    bool answered = false;
    hush::encoder_config config;
    config.codec_name    = codec_name;
    config.global_header = false;
    config.time_base     = {1, 90000};

    hush::video_streamer streamer(client.offer_callback(publisher_id));

    auto process_messages = [&]
    {
        while (auto message = client.next())
        {
            const auto type = field(*message, "type");
            if (type == "publisher_answer" && field(*message, "publisher_id") == publisher_id &&
                !answered)
            {
                streamer.set_remote_description(field(*message, "sdp"));
                answered = true;
            }
            else if (type == "stop_stream" && field(*message, "publisher_id") == publisher_id)
            {
                stopped = true;
                break;
            }
            else if (type == "error")
                spdlog::warn("Signaling error: {}", json::serialize(*message));
        }
        return !stopped && !client.disconnected() && !shutdown_requested.load();
    };

    streamer.start();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (process_messages() && !streamer.is_open())
    {
        if (std::chrono::steady_clock::now() >= deadline)
            throw std::runtime_error("Publisher negotiation timed out");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (stopped || client.disconnected() || shutdown_requested.load())
        return 0;

    hush::video_encoder encoder(config);

    hush::frame_ptr frame(av_frame_alloc());
    hush::packet_ptr pkt(av_packet_alloc());

    if (!frame || !pkt)
    {
        spdlog::error("Failed to allocate frame or packet");
        return 1;
    }

    frame->format = config.pixel_format;
    frame->width  = config.width;
    frame->height = config.height;

    int ret = av_frame_get_buffer(frame.get(), 0);

    if (ret < 0)
    {
        spdlog::error("Failed to allocate frame buffer: {}", ffmpeg_error(ret));
        return 1;
    }

#ifdef HUSH_HAS_LIBCAMERA
    hush::camera_config capture_config;
    capture_config.width      = config.width;
    capture_config.height     = config.height;
    capture_config.frame_rate = static_cast<int>(av_q2d(config.frame_rate));

    hush::camera_capture capture(capture_config);
    capture.start();

    std::optional<std::uint64_t> first_timestamp_ns;
    std::optional<std::uint64_t> last_timestamp_ns;

    std::int64_t last_pts = AV_NOPTS_VALUE;
#else
    const auto frame_interval = std::chrono::duration<double>(1.0 / av_q2d(config.frame_rate));

    const auto start_time = std::chrono::steady_clock::now();

    std::int64_t i = 0;
#endif

    spdlog::info("Starting live video stream");

    constexpr auto statistics_interval = std::chrono::seconds(5);

    auto last_statistics_time = std::chrono::steady_clock::now();

    auto previous_statistics = streamer.statistics();

    while (process_messages() && streamer.is_open())
    {
#ifdef HUSH_HAS_LIBCAMERA
        std::uint64_t timestamp_ns = 0;

        if (!capture.read_frame(frame.get(), timestamp_ns))
            continue;

        if (shutdown_requested.load(std::memory_order_relaxed))
            break;

        if (last_timestamp_ns && timestamp_ns <= *last_timestamp_ns)
        {
            spdlog::warn("Non-monotonic camera timestamp");
            continue;
        }

        if (!first_timestamp_ns)
            first_timestamp_ns = timestamp_ns;

        const auto elapsed_ns = timestamp_ns - *first_timestamp_ns;

        if (elapsed_ns > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        {
            throw std::runtime_error("Camera timestamp overflow");
        }

        const auto pts =
            av_rescale_q(static_cast<std::int64_t>(elapsed_ns), AVRational{1, 1000000000},
                         encoder.get_codec_context()->time_base);

        if (last_pts != AV_NOPTS_VALUE && pts <= last_pts)
        {
            spdlog::warn("Non-monotonic presentation timestamp");
            continue;
        }

        frame->pts = pts;

        last_timestamp_ns = timestamp_ns;
        last_pts          = pts;
#else
        std::this_thread::sleep_until(start_time + frame_interval * i);

        ret = av_frame_make_writable(frame.get());

        if (ret < 0)
        {
            spdlog::error("Failed to make frame writable: {}", ffmpeg_error(ret));
            return 1;
        }

        for (int y = 0; y < frame->height; y++)
        {
            for (int x = 0; x < frame->width; x++)
            {
                frame->data[0][y * frame->linesize[0] + x] = x + y + i * 3;
            }
        }

        for (int y = 0; y < frame->height / 2; y++)
        {
            for (int x = 0; x < frame->width / 2; x++)
            {
                frame->data[1][y * frame->linesize[1] + x] = 128 + y + i * 2;

                frame->data[2][y * frame->linesize[2] + x] = 64 + x + i * 5;
            }
        }

        frame->pts =
            av_rescale_q(i, av_inv_q(config.frame_rate), encoder.get_codec_context()->time_base);
#endif
        if (shutdown_requested.load(std::memory_order_relaxed))
            break;

        if (measure_latency)
            embed_timestamp(frame.get());

        ret = encoder.send_frame(frame.get());

        if (ret < 0)
        {
            spdlog::error("Failed to send frame: {}", ffmpeg_error(ret));
            return 1;
        }

        ret = receive_packets(encoder, pkt.get(), streamer, encoder.get_codec_context()->time_base);

        if (ret < 0)
            return 1;

        const auto now = std::chrono::steady_clock::now();

        if (now - last_statistics_time >= statistics_interval)
        {
            const auto current = streamer.statistics();

            const auto elapsed = std::chrono::duration<double>(now - last_statistics_time).count();

            const auto packets = current.packets - previous_statistics.packets;

            const auto bytes = current.bytes - previous_statistics.bytes;

            const auto bitrate = static_cast<double>(bytes) * 8.0 / elapsed / 1'000'000.0;

            spdlog::info("[RTP TX] packets={} total={} bitrate={:.3f} Mbps "
                         "missing={} duplicates={} reordered={} invalid={}",
                         packets, current.packets, bitrate, current.missing_packets,
                         current.duplicate_packets, current.reordered_packets,
                         current.invalid_packets);

            previous_statistics  = current;
            last_statistics_time = now;
        }

#ifndef HUSH_HAS_LIBCAMERA
        ++i;
#endif
    }

    if (shutdown_requested.load(std::memory_order_relaxed))
        spdlog::info("Shutdown requested");

#ifdef HUSH_HAS_LIBCAMERA
    capture.stop();
#endif

    spdlog::info("Video stream ended");

    streamer.close();
    return stopped || shutdown_requested.load() || client.disconnected() ? 0 : 1;
}
} // namespace

int main(int argc, char **argv)
{
    hush::logging_context logging;
    if (std::signal(SIGINT, handle_signal) == SIG_ERR ||
        std::signal(SIGTERM, handle_signal) == SIG_ERR)
        return 1;

    if (argc < 5 || argc > 6 || (argc == 6 && std::string_view(argv[5]) != "--measure-latency"))
    {
        spdlog::error("Usage: {} <encoder> <ws-url> <device-id> <token-file> [--measure-latency]",
                      argv[0]);
        return 1;
    }

    std::string token;
    try
    {
        token = read_device_token(argv[4]);
    }
    catch (const std::exception &error)
    {
        spdlog::error("{}", error.what());
        return 1;
    }

    auto retry_delay               = std::chrono::seconds(1);
    constexpr auto max_retry_delay = std::chrono::seconds(30);

    while (!shutdown_requested.load())
    {
        try
        {
            spdlog::info("Connecting to signaling server: {}", argv[2]);
            signaling_client client(argv[2], argv[3], token);
            bool registered     = false;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
            while (!shutdown_requested.load() && !client.disconnected())
            {
                if (!registered && std::chrono::steady_clock::now() >= deadline)
                    throw std::runtime_error("Device registration timed out");
                auto message = client.next();
                if (!message)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    continue;
                }
                const auto type = field(*message, "type");
                if (type == "device_registered")
                {
                    registered  = true;
                    retry_delay = std::chrono::seconds(1);
                    spdlog::info("Device registered; waiting for viewers");
                }
                else if (type == "start_stream" && registered)
                {
                    const auto publisher_id = field(*message, "publisher_id");
                    int result              = 1;
                    try
                    {
                        result = run_stream(client, publisher_id, argv[1], argc == 6);
                    }
                    catch (const std::exception &e)
                    {
                        spdlog::error("Stream failed: {}", e.what());
                    }
                    if (result != 0 && !client.disconnected() && !shutdown_requested.load())
                        client.send({{"type", "stop_stream"}, {"publisher_id", publisher_id}});
                    spdlog::info("Returned to idle");
                }
                else if (type == "error")
                {
                    spdlog::error("Signaling error: {}", json::serialize(*message));
                    if (!registered)
                        throw std::runtime_error("Device registration rejected");
                }
            }
            if (!shutdown_requested.load())
                spdlog::warn("Signaling connection lost");
        }
        catch (const std::exception &error)
        {
            spdlog::error("Signaling session failed: {}", error.what());
        }

        if (shutdown_requested.load())
            break;

        spdlog::info("Reconnecting in {} seconds", retry_delay.count());
        const auto retry_at = std::chrono::steady_clock::now() + retry_delay;
        while (!shutdown_requested.load() && std::chrono::steady_clock::now() < retry_at)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));

        retry_delay = std::min(retry_delay * 2, max_retry_delay);
    }
    spdlog::info("Shutting down hush-device");
    return 0;
}
