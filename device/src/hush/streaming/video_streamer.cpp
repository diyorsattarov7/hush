#include <hush/media/rtp_statistics_handler.hpp>
#include <hush/streaming/video_streamer.hpp>

#include <rtc/pacinghandler.hpp>
#include <spdlog/spdlog.h>

#include <chrono>
#include <cstddef>
#include <random>
#include <sstream>
#include <stdexcept>

namespace hush
{

video_streamer::video_streamer(description_callback on_description)
{
    rtc::Configuration config;
    config.disableAutoNegotiation = true;

    peer_connection_ = std::make_shared<rtc::PeerConnection>(config);

    peer_connection_->onStateChange(
        [](rtc::PeerConnection::State state)
        {
            std::ostringstream stream;
            stream << state;

            spdlog::info("Connection state: {}", stream.str());
        });

    std::weak_ptr<rtc::PeerConnection> weak_peer = peer_connection_;

    peer_connection_->onGatheringStateChange(
        [weak_peer,
         on_description = std::move(on_description)](rtc::PeerConnection::GatheringState state)
        {
            std::ostringstream stream;
            stream << state;

            spdlog::info("Gathering state: {}", stream.str());

            if (state != rtc::PeerConnection::GatheringState::Complete)
                return;

            try
            {
                const auto peer = weak_peer.lock();

                if (!peer)
                    return;

                const auto description = peer->localDescription();

                if (!description)
                    return;

                if (on_description)
                {
                    on_description(std::string(*description));
                }
                else
                {
                    spdlog::info("\n--- SDP OFFER ---\n{}\n--- END SDP OFFER ---",
                                 std::string(*description));
                }
            }
            catch (const std::exception &error)
            {
                spdlog::error("SDP callback failed: {}", error.what());
            }
        });

    constexpr uint8_t payload_type = 96;

    std::random_device random;
    const rtc::SSRC ssrc = random();

    rtc::Description::Video media("video", rtc::Description::Direction::SendOnly);

    media.addH264Codec(payload_type);
    media.addSSRC(ssrc, "hush-video", "hush-stream", "video");

    video_track_ = peer_connection_->addTrack(media);

    rtp_config_ = std::make_shared<rtc::RtpPacketizationConfig>(ssrc, "hush-video", payload_type,
                                                                rtc::H264RtpPacketizer::ClockRate);

    auto packetizer = std::make_shared<rtc::H264RtpPacketizer>(
        rtc::NalUnit::Separator::StartSequence, rtp_config_);

    packetizer->addToChain(
        std::make_shared<rtp_statistics_handler>(statistics_, rtp_statistics_direction::outgoing));

    packetizer->addToChain(std::make_shared<rtc::RtcpSrReporter>(rtp_config_));
    packetizer->addToChain(std::make_shared<rtc::RtcpNackResponder>());

    constexpr double pacing_bitrate = 6'000'000.0;
    constexpr auto pacing_interval = std::chrono::milliseconds(2);
    constexpr std::size_t max_queued_packets = 256;

    auto pacing_handler = std::make_shared<rtc::PacingHandler>(
        pacing_bitrate, pacing_interval, max_queued_packets);

    pacing_handler->onOverflow(
        []()
        {
            spdlog::warn("RTP pacing queue overflow");
        });

    packetizer->addToChain(pacing_handler);

    video_track_->setMediaHandler(packetizer);

    video_track_->onOpen([]() { spdlog::info("Video track opened"); });

    video_track_->onClosed([]() { spdlog::info("Video track closed"); });
}

video_streamer::~video_streamer()
{
    try
    {
        close();
    }
    catch (...)
    {
        // Destructors must not propagate exceptions.
    }
}

void video_streamer::start() { peer_connection_->setLocalDescription(); }

void video_streamer::set_remote_description(const std::string &sdp)
{
    peer_connection_->setRemoteDescription(rtc::Description(sdp, "answer"));
}

bool video_streamer::is_open() const { return video_track_ && video_track_->isOpen(); }

bool video_streamer::send_packet(const AVPacket *packet, AVRational time_base)
{
    if (!packet || !packet->data || packet->size <= 0)
    {
        return false;
    }

    if (!is_open())
    {
        return false;
    }

    if (packet->pts == AV_NOPTS_VALUE)
    {
        throw std::runtime_error("Video packet has no presentation timestamp");
    }

    const double seconds = static_cast<double>(packet->pts) * av_q2d(time_base);

    video_track_->sendFrame(reinterpret_cast<const std::byte *>(packet->data),
                            static_cast<std::size_t>(packet->size),
                            std::chrono::duration<double>(seconds));

    return true;
}

void video_streamer::close()
{
    if (video_track_ && !video_track_->isClosed())
    {
        video_track_->close();
    }

    if (peer_connection_)
    {
        peer_connection_->close();
    }
}

rtp_statistics_snapshot video_streamer::statistics() const { return statistics_->snapshot(); }

} // namespace hush
