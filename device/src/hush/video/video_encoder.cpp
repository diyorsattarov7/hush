#include <hush/video/video_encoder.hpp>

#include <spdlog/spdlog.h>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavcodec/codec.h>
#include <libavutil/error.h>
}

#include <stdexcept>
#include <string>

namespace hush
{

video_encoder::video_encoder(const encoder_config &config)
{
    spdlog::debug("Initializing video encoder: {}", config.codec_name);

    const AVCodec *codec = avcodec_find_encoder_by_name(config.codec_name.c_str());

    if (!codec)
        throw std::runtime_error("Encoder not found: " + config.codec_name);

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

    if (config.global_header)
        codec_context_->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    int ret = avcodec_open2(codec_context_.get(), codec, nullptr);

    if (ret < 0)
    {
        char error[AV_ERROR_MAX_STRING_SIZE]{};
        av_strerror(ret, error, sizeof(error));

        throw std::runtime_error(std::string("Failed to open encoder: ") + error);
    }

    packet_.reset(av_packet_alloc());

    if (!packet_)
        throw std::runtime_error("Failed to allocate packet");

    spdlog::info("Video encoder initialized: {}", config.codec_name);

    spdlog::debug("Resolution: {}x{}", config.width, config.height);
    spdlog::debug("Frame rate: {}/{}", config.frame_rate.num, config.frame_rate.den);
    spdlog::debug("Bit rate: {} bps", config.bit_rate);
    spdlog::debug("Time base: {}/{}", config.time_base.num, config.time_base.den);
    spdlog::debug("Global header: {}", config.global_header);
}

const AVCodecContext *video_encoder::get_codec_context() { return codec_context_.get(); }

int video_encoder::send_frame(const AVFrame *frame)
{
    return avcodec_send_frame(codec_context_.get(), frame);
}

int video_encoder::receive_packet(AVPacket *packet)
{
    return avcodec_receive_packet(codec_context_.get(), packet);
}

int video_encoder::flush()
{
    spdlog::debug("Flushing video encoder");

    return send_frame(nullptr);
}

} // namespace hush
