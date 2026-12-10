#ifndef HUSH_VIDEO_MUXER_HPP
#define HUSH_VIDEO_MUXER_HPP

#include <hush/video/ffmpeg_types.hpp>

namespace hush
{

class video_muxer
{
public:
    video_muxer(const std::string &filename, const AVCodecContext *codec_context);

    int write_header();
    int write_packet(AVPacket *packet);
    int finalize();

private:
    format_context_ptr format_context_;
    io_context_ptr io_context_;
    AVStream *stream_ = nullptr;
    AVRational encoder_time_base_{};
};

} // namespace hush

#endif // HUSH_VIDEO_MUXER_HPP
