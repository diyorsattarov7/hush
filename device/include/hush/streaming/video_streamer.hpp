#ifndef HUSH_VIDEO_STREAMER_HPP
#define HUSH_VIDEO_STREAMER_HPP

#include <hush/video/ffmpeg_types.hpp>
#include <rtc/rtc.hpp>

#include <memory>
#include <string>

namespace hush
{

class video_streamer
{
public:
    video_streamer();
    ~video_streamer();

    video_streamer(const video_streamer &)            = delete;
    video_streamer &operator=(const video_streamer &) = delete;

    void start();

    void set_remote_description(const std::string &sdp);

    bool is_open() const;

    bool send_packet(const AVPacket *packet, AVRational time_base);

    void close();

private:
    std::shared_ptr<rtc::PeerConnection> peer_connection_;
    std::shared_ptr<rtc::Track> video_track_;
    std::shared_ptr<rtc::RtpPacketizationConfig> rtp_config_;
};

} // namespace hush

#endif
