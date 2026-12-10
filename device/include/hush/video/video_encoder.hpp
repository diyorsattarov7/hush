#ifndef HUSH_VIDEO_ENCODER_HPP
#define HUSH_VIDEO_ENCODER_HPP

#include <hush/video/ffmpeg_types.hpp>

#include <cstdint>
#include <string>

namespace hush
{

struct encoder_config
{
    std::string codec_name     = "h264_v4l2m2m";
    int width                  = 1920;
    int height                 = 1080;
    std::int64_t bit_rate      = 4000000;
    AVRational frame_rate      = {30, 1};
    AVRational time_base       = {1, 30};
    AVPixelFormat pixel_format = AV_PIX_FMT_YUV420P;
    int max_b_frames           = 0;
    bool global_header         = false;
};

class video_encoder
{
public:
    explicit video_encoder(const encoder_config &config);

    const AVCodecContext *get_codec_context();

    int send_frame(const AVFrame *frame);
    int receive_packet(AVPacket *packet);
    int flush();

private:
    codec_context_ptr codec_context_;
    packet_ptr packet_;
};

} // namespace hush
#endif // HUSH_VIDEO_ENCODER_HPP
