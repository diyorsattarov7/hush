#include <hush/logging.hpp>
#include <hush/streaming/video_streamer.hpp>
#include <hush/video/ffmpeg_types.hpp>
#include <hush/video/video_encoder.hpp>

#ifdef HUSH_HAS_LIBCAMERA
#include <hush/camera/camera_capture.hpp>
#endif

#include <spdlog/spdlog.h>

extern "C"
{
#include <libavutil/error.h>
#include <libavutil/mathematics.h>
}

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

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

std::string read_sdp()
{
    std::string sdp;
    std::string line;

    while (std::getline(std::cin, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }

        if (line == "END")
        {
            break;
        }

        if (!line.empty())
        {
            sdp += line + "\r\n";
        }
    }

    return sdp;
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
} // namespace

int main(int argc, char **argv)
{
    hush::init_logging();

    if (std::signal(SIGINT, handle_signal) == SIG_ERR ||
        std::signal(SIGTERM, handle_signal) == SIG_ERR)
    {
        spdlog::error("Failed to register signal handlers");
        return 1;
    }

    if (argc < 2 || argc > 3 || (argc == 3 && std::string_view(argv[2]) != "--measure-latency"))
    {
        spdlog::error("Usage: {} <encoder> [--measure-latency]", argv[0]);
        return 1;
    }

    const bool measure_latency = argc == 3;

    spdlog::info("Starting hush-device");

    spdlog::info("Latency instrumentation: {}", measure_latency ? "enabled" : "disabled");

    try
    {
        hush::encoder_config config;
        config.codec_name    = argv[1];
        config.global_header = false;
        config.time_base     = {1, 90000};

        hush::video_encoder encoder(config);
        hush::video_streamer streamer;

        streamer.start();

        spdlog::info("Waiting for SDP answer");
        spdlog::info("Paste the answer followed by END on a separate line");

        std::string sdp = read_sdp();

        if (shutdown_requested.load(std::memory_order_relaxed))
        {
            spdlog::info("Shutdown requested during SDP input");
            return 0;
        }

        if (sdp.empty())
        {
            spdlog::error("Empty SDP answer");
            return 1;
        }

        streamer.set_remote_description(sdp);

        spdlog::info("Waiting for video track to open");

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);

        while (!shutdown_requested.load(std::memory_order_relaxed) && !streamer.is_open())
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                spdlog::error("Connection timed out");
                return 1;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        if (shutdown_requested.load(std::memory_order_relaxed))
        {
            spdlog::info("Shutdown requested during connection setup");
            streamer.close();
            return 0;
        }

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

        while (!shutdown_requested.load(std::memory_order_relaxed) && streamer.is_open())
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

            frame->pts = av_rescale_q(i, av_inv_q(config.frame_rate),
                                      encoder.get_codec_context()->time_base);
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

            ret = receive_packets(encoder, pkt.get(), streamer,
                                  encoder.get_codec_context()->time_base);

            if (ret < 0)
                return 1;

            const auto now = std::chrono::steady_clock::now();

            if (now - last_statistics_time >= statistics_interval)
            {
                const auto current = streamer.statistics();

                const auto elapsed =
                    std::chrono::duration<double>(now - last_statistics_time).count();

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
    }
    catch (const std::exception &e)
    {
        spdlog::error("{}", e.what());
        return 1;
    }

    spdlog::info("Shutting down hush-device");

    return 0;
}
