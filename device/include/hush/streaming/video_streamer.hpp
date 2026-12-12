#ifndef HUSH_VIDEO_STREAMER_HPP
#define HUSH_VIDEO_STREAMER_HPP

#include <hush/media/rtp_statistics.hpp>
#include <hush/video/ffmpeg_types.hpp>

#include <rtc/rtc.hpp>

#include <functional>
#include <memory>
#include <string>

namespace hush
{

class video_streamer
{
public:
    using description_callback = std::function<void(std::string)>;
    explicit video_streamer(description_callback on_description = {});

    video_streamer();
    ~video_streamer();

    video_streamer(const video_streamer &)            = delete;
    video_streamer &operator=(const video_streamer &) = delete;

    void start();

    void set_remote_description(const std::string &sdp);

    bool is_open() const;

    bool send_packet(const AVPacket *packet, AVRational time_base);

    void close();

    [[nodiscard]]
    rtp_statistics_snapshot statistics() const;

private:
    std::shared_ptr<rtc::PeerConnection> peer_connection_;
    std::shared_ptr<rtc::Track> video_track_;
    std::shared_ptr<rtc::RtpPacketizationConfig> rtp_config_;
    std::shared_ptr<rtp_statistics> statistics_ = std::make_shared<rtp_statistics>();
};

} // namespace hush

#endif
