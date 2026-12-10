#include <hush/video/video_muxer.hpp>

#include <spdlog/spdlog.h>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavutil/error.h>
}

#include <stdexcept>
#include <string>

namespace hush
{

video_muxer::video_muxer(const std::string &filename, const AVCodecContext *codec_context)
{
    spdlog::debug("Initializing video muxer: {}", filename);

    if (!codec_context)
        throw std::invalid_argument("Codec context is null");

    AVFormatContext *context = nullptr;

    int ret = avformat_alloc_output_context2(&context, nullptr, nullptr, filename.c_str());

    format_context_.reset(context);

    if (ret < 0)
    {
        char error[AV_ERROR_MAX_STRING_SIZE]{};
        av_strerror(ret, error, sizeof(error));

        throw std::runtime_error(std::string("Failed to allocate format context: ") + error);
    }

    if (!format_context_)
        throw std::runtime_error("Failed to allocate format context");

    stream_ = avformat_new_stream(format_context_.get(), nullptr);

    if (!stream_)
        throw std::runtime_error("Failed to create video stream");

    ret = avcodec_parameters_from_context(stream_->codecpar, codec_context);

    if (ret < 0)
    {
        char error[AV_ERROR_MAX_STRING_SIZE]{};
        av_strerror(ret, error, sizeof(error));

        throw std::runtime_error(std::string("Failed to copy codec parameters: ") + error);
    }

    encoder_time_base_ = codec_context->time_base;
    stream_->time_base = encoder_time_base_;

    if (!(format_context_->oformat->flags & AVFMT_NOFILE))
    {
        AVIOContext *io = nullptr;

        ret = avio_open(&io, filename.c_str(), AVIO_FLAG_WRITE);

        io_context_.reset(io);

        if (ret < 0)
        {
            char error[AV_ERROR_MAX_STRING_SIZE]{};
            av_strerror(ret, error, sizeof(error));

            throw std::runtime_error(std::string("Failed to open output file: ") + error);
        }

        format_context_->pb = io_context_.get();
    }

    spdlog::info("Video muxer initialized: {}", filename);
    spdlog::debug("Container format: {}", format_context_->oformat->name);
    spdlog::debug("Video stream index: {}", stream_->index);
}

int video_muxer::write_header()
{
    spdlog::debug("Writing container header");

    return avformat_write_header(format_context_.get(), nullptr);
}

int video_muxer::write_packet(AVPacket *packet)
{
    av_packet_rescale_ts(packet, encoder_time_base_, stream_->time_base);

    packet->stream_index = stream_->index;

    return av_interleaved_write_frame(format_context_.get(), packet);
}

int video_muxer::finalize()
{
    spdlog::debug("Finalizing video container");

    int ret = av_write_trailer(format_context_.get());

    int close_ret = 0;

    if (io_context_)
    {
        AVIOContext *io = io_context_.release();

        format_context_->pb = nullptr;

        close_ret = avio_closep(&io);
    }

    if (ret >= 0 && close_ret >= 0)
        spdlog::info("Video container finalized");

    return ret < 0 ? ret : close_ret;
}

} // namespace hush
