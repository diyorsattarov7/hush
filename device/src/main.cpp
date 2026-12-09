extern "C"
{
#include <libavcodec/avcodec.h>

#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
};

#include <cerrno>
#include <cstdio>
#include <memory>

#include <iostream>

struct frame_deleter
{
    void operator()(AVFrame *frame) const noexcept { av_frame_free(&frame); }
};

struct packet_deleter
{
    void operator()(AVPacket *packet) const noexcept
    {
        av_packet_free(&packet);
    }
};

struct codec_context_deleter
{
    void operator()(AVCodecContext *c) const noexcept
    {
        avcodec_free_context(&c);
    }
};

struct file_deleter
{
    void operator()(FILE *file) const noexcept
    {
        if (file)
            fclose(file);
    }
};

// .get() returns raw pointer without transferring ownership
// .reset() free the resource and becomes empty
// .reset(ptr) frees the old resource and owns the new one
// .release() gives up ownership wihtout freeing the reseource and returns the
// raw pointer
// std::move() enables ownership transfer to another smart pointer

using frame_ptr = std::unique_ptr<AVFrame, frame_deleter>;
using packet_ptr = std::unique_ptr<AVPacket, packet_deleter>;
using codec_context_ptr =
    std::unique_ptr<AVCodecContext, codec_context_deleter>;
using file_ptr = std::unique_ptr<FILE, file_deleter>;

int receive_packets(AVCodecContext *c, AVPacket *pkt, FILE *f)
{
    int ret;
    while (true)
    {
        ret = avcodec_receive_packet(c, pkt);

        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
            break;

        if (ret < 0)
        {
            std::cerr << "error: " << ret << std::endl;
            return ret;
        }

        if (fwrite(pkt->data, 1, pkt->size, f) != pkt->size)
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

    /*
     * generate 300 synthetic frames 1920x1080 YUV420P
     * 30 fps 4 Mbps
     * h264_v4l2m2m
     * disable b frames
     * manage resources using RAII
     * write the compressed output to test.h264
     */

    const char *filename = argv[1];
    const char *codec_name = argv[2];

    const AVCodec *codec;
    codec_context_ptr c;
    frame_ptr frame;
    packet_ptr pkt;
    file_ptr f;

    codec = avcodec_find_encoder_by_name(codec_name);

    if (codec == nullptr)
    {
        std::cerr << "Encoder not found" << std::endl;
        return 1;
    }

    // c = avcodec_alloc_context3(codec);
    c.reset(avcodec_alloc_context3(codec));

    if (c == nullptr)
    {
        std::cerr << "Failed to allocate context" << std::endl;
        return 1;
    }

    c->width = 1920;
    c->height = 1080;
    c->bit_rate = 4000000;
    c->time_base = AVRational{1, 30};
    c->framerate = AVRational{30, 1};
    c->pix_fmt = AV_PIX_FMT_YUV420P;
    c->max_b_frames = 0;

    int ret = avcodec_open2(c.get(), codec, nullptr);

    if (ret < 0)
    {
        std::cerr << "avcodec_open2 failed" << std::endl;
        return 1;
    }

    frame.reset(av_frame_alloc());
    pkt.reset(av_packet_alloc());

    if (frame == nullptr || pkt == nullptr)
    {
        std::cerr << "Failed to allocate frame or packet" << std::endl;
        return 1;
    }

    frame->format = c->pix_fmt;
    frame->width = c->width;
    frame->height = c->height;

    ret = av_frame_get_buffer(frame.get(), 0);

    if (ret < 0)
    {
        std::cerr << "av_frame_get_buffer failed" << std::endl;
        return 1;
    }

    f.reset(fopen(filename, "wb"));

    if (f == nullptr)
    {
        std::cerr << "Failed to open output file" << std::endl;
        return 1;
    }

    for (int i = 0; i < 300; i++)
    {
        if (av_frame_make_writable(frame.get()) < 0)
        {
            std::cerr << "av_frame_make_writable failed" << std::endl;
            return -1;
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

        ret = avcodec_send_frame(c.get(), frame.get());

        if (ret < 0)
        {
            std::cerr << "Failed to send frame" << ret << std::endl;
            return 1;
        }

        ret = receive_packets(c.get(), pkt.get(), f.get());

        if (ret < 0)
        {
            std::cerr << "failed to send frame: " << ret << std::endl;
            return 1;
        }
    }

    ret = avcodec_send_frame(c.get(), nullptr);

    if (ret < 0)
    {
        std::cerr << "Failed to flush encoder" << std::endl;
        return 1;
    }

    ret = receive_packets(c.get(), pkt.get(), f.get());

    if (ret < 0)
    {
        return 1;
    }

    if (std::fclose(f.release()) != 0)
    {
        std::cerr << "Failed to close output file" << std::endl;
    }

    std::cout << "Encoding completed succesfully: " << filename << std::endl;

    return 0;
}
