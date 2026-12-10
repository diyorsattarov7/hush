#include <video_encoder.hpp>

#include <libavcodec/codec.h>

#include <stdexcept>

namespace hush
{
video_encoder::video_encoder(const encoder_config &config)
{
    const AVCodec *codec =
        avcodec_find_encoder_by_name(config.codec_name.data());

    if (!codec)
        throw std::runtime_error("Encoder not found");

    codec_context_.reset(avcodec_alloc_context3(codec));

    if (!codec_context_)
        throw std::runtime_error("Failed to allocate codec context");

    codec_context_->width        = config.width;
    codec_context_->height       = config.height;
    codec_context_->bit_rate     = config.bit_rate;
    codec_context_->time_base    = config.time_base;
    codec_context_->framerate    = config.frame_rate;
    codec_context_->pix_fmt      = config.pixel_format;
    codec_context_->max_b_frames = config.max_b_frames;

    int ret = avcodec_open2(codec_context_.get(), codec, nullptr);

    if (ret < 0)
        throw std::runtime_error("Failed to open encoder");

    packet_.reset(av_packet_alloc());

    if (!packet_)
        throw std::runtime_error("Failed to allocate packet");
}

int video_encoder::send_frame(const AVFrame *frame)
{
    return avcodec_send_frame(codec_context_.get(), frame);
}

int video_encoder::receive_packet(AVPacket *packet)
{
    return avcodec_receive_packet(codec_context_.get(), packet);
}

int video_encoder::flush() { return send_frame(nullptr); }

} // namespace hush
