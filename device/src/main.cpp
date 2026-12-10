#include "ffmpeg_types.hpp"
#include "video_encoder.hpp"

#include <cerrno>
#include <cstdio>
#include <exception>
#include <iostream>

int receive_packets(hush::video_encoder &encoder, AVPacket *pkt, FILE *f)
{
    while (true)
    {
        int ret = encoder.receive_packet(pkt);

        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
            break;

        if (ret < 0)
        {
            std::cerr << "Failed to receive packet: " << ret << std::endl;
            return ret;
        }

        const auto size = static_cast<std::size_t>(pkt->size);

        if (std::fwrite(pkt->data, 1, size, f) != size)
        {
            std::cerr << "Failed to write packet" << std::endl;
            av_packet_unref(pkt);
            return AVERROR(EIO);
        }

        av_packet_unref(pkt);
    }

    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 3)
    {
        std::cerr << "Usage: " << argv[0] << " <filename> <encoder>"
                  << std::endl;
        return 1;
    }

    const char *filename = argv[1];

    try
    {
        hush::encoder_config config;
        config.codec_name = argv[2];

        hush::video_encoder encoder(config);

        hush::frame_ptr frame(av_frame_alloc());
        hush::packet_ptr pkt(av_packet_alloc());

        if (!frame || !pkt)
        {
            std::cerr << "Failed to allocate frame or packet" << std::endl;
            return 1;
        }

        frame->format = config.pixel_format;
        frame->width  = config.width;
        frame->height = config.height;

        int ret = av_frame_get_buffer(frame.get(), 0);

        if (ret < 0)
        {
            std::cerr << "Failed to allocate frame buffer" << std::endl;
            return 1;
        }

        hush::file_ptr f(std::fopen(filename, "wb"));

        if (!f)
        {
            std::cerr << "Failed to open output file" << std::endl;
            return 1;
        }

        for (int i = 0; i < 300; i++)
        {
            if (av_frame_make_writable(frame.get()) < 0)
            {
                std::cerr << "Failed to make frame writable" << std::endl;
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
                    frame->data[1][y * frame->linesize[1] + x] =
                        128 + y + i * 2;

                    frame->data[2][y * frame->linesize[2] + x] = 64 + x + i * 5;
                }
            }

            frame->pts = i;

            ret = encoder.send_frame(frame.get());

            if (ret < 0)
            {
                std::cerr << "Failed to send frame: " << ret << std::endl;
                return 1;
            }

            ret = receive_packets(encoder, pkt.get(), f.get());

            if (ret < 0)
                return 1;
        }

        ret = encoder.flush();

        if (ret < 0)
        {
            std::cerr << "Failed to flush encoder: " << ret << std::endl;
            return 1;
        }

        ret = receive_packets(encoder, pkt.get(), f.get());

        if (ret < 0)
            return 1;

        if (std::fclose(f.release()) != 0)
        {
            std::cerr << "Failed to close output file" << std::endl;
            return 1;
        }

        std::cout << "Encoding completed successfully: " << filename
                  << std::endl;
    }
    catch (const std::exception &e)
    {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
