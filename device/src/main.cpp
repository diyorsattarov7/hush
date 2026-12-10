#include <ffmpeg_types.hpp>
#include <video_encoder.hpp>
#include <video_muxer.hpp>

#include <spdlog/spdlog.h>

extern "C"
{
#include <libavutil/error.h>
}

#include <cerrno>
#include <exception>
#include <string>

std::string ffmpeg_error(int ret)
{
    char error[AV_ERROR_MAX_STRING_SIZE]{};

    av_strerror(ret, error, sizeof(error));

    return error;
}

int receive_packets(hush::video_encoder &encoder, AVPacket *pkt, hush::video_muxer &muxer)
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

        ret = muxer.write_packet(pkt);

        if (ret < 0)
        {
            spdlog::error("Failed to mux packet: {}", ffmpeg_error(ret));
            return ret;
        }
    }

    return 0;
}

int main(int argc, char **argv)
{
    spdlog::set_level(spdlog::level::debug);
    spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");

    if (argc != 3)
    {
        spdlog::error("Usage: {} <filename> <encoder>", argv[0]);
        return 1;
    }

    const char *filename = argv[1];

    spdlog::info("Starting hush-device");

    try
    {
        hush::encoder_config config;
        config.codec_name    = argv[2];
        config.global_header = true;

        hush::video_encoder encoder(config);
        hush::video_muxer muxer(filename, encoder.get_codec_context());

        int ret = muxer.write_header();

        if (ret < 0)
        {
            spdlog::error("Failed to write container header: {}", ffmpeg_error(ret));
            return 1;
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

        ret = av_frame_get_buffer(frame.get(), 0);

        if (ret < 0)
        {
            spdlog::error("Failed to allocate frame buffer: {}", ffmpeg_error(ret));
            return 1;
        }

        constexpr int frame_count = 300;

        spdlog::info("Encoding {} synthetic frames", frame_count);

        for (int i = 0; i < frame_count; i++)
        {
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

            frame->pts = i;

            ret = encoder.send_frame(frame.get());

            if (ret < 0)
            {
                spdlog::error("Failed to send frame: {}", ffmpeg_error(ret));
                return 1;
            }

            ret = receive_packets(encoder, pkt.get(), muxer);

            if (ret < 0)
                return 1;
        }

        ret = encoder.flush();

        if (ret < 0)
        {
            spdlog::error("Failed to flush encoder: {}", ffmpeg_error(ret));
            return 1;
        }

        ret = receive_packets(encoder, pkt.get(), muxer);

        if (ret < 0)
            return 1;

        ret = muxer.finalize();

        if (ret < 0)
        {
            spdlog::error("Failed to finalize container: {}", ffmpeg_error(ret));
            return 1;
        }

        spdlog::info("Encoding completed successfully: {}", filename);
    }
    catch (const std::exception &e)
    {
        spdlog::error("{}", e.what());
        return 1;
    }

    spdlog::info("Shutting down hush-device");

    return 0;
}
