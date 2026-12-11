#include <hush/media/media_subscriber.hpp>

#include <spdlog/spdlog.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <random>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace hush
{

struct media_subscriber::implementation
{
    static constexpr uint8_t payload_type = 96;

    std::shared_ptr<rtc::PeerConnection> peer_connection;
    std::shared_ptr<rtc::Track> video_track;
    std::shared_ptr<rtc::RtpPacketizationConfig> rtp_config;

    description_callback on_description;

    rtc::SSRC ssrc;

    std::mutex send_mutex;
    std::atomic<bool> closed{false};

    explicit implementation(description_callback description_handler)
        : on_description(std::move(description_handler)), ssrc(generate_ssrc())
    {
        rtc::Configuration config;
        config.disableAutoNegotiation = true;

        peer_connection = std::make_shared<rtc::PeerConnection>(config);

        rtc::Description::Video media("video", rtc::Description::Direction::SendOnly);

        media.addH264Codec(payload_type);

        media.addSSRC(ssrc, "hush-sfu", "hush-stream", "video");

        video_track = peer_connection->addTrack(media);

        rtp_config = std::make_shared<rtc::RtpPacketizationConfig>(
            ssrc, "hush-sfu", payload_type, rtc::H264RtpPacketizer::ClockRate);

        auto reporter = std::make_shared<rtc::RtcpSrReporter>(rtp_config);

        reporter->addToChain(std::make_shared<rtc::RtcpNackResponder>());

        video_track->setMediaHandler(reporter);
    }

    static rtc::SSRC generate_ssrc()
    {
        std::random_device random;

        std::uniform_int_distribution<rtc::SSRC> distribution(1, UINT32_MAX);

        return distribution(random);
    }

    void initialize(const std::shared_ptr<implementation> &self)
    {
        std::weak_ptr<implementation> weak_self = self;

        peer_connection->onStateChange(
            [weak_self](rtc::PeerConnection::State state)
            {
                auto self = weak_self.lock();

                if (!self)
                {
                    return;
                }

                std::ostringstream stream;
                stream << state;

                spdlog::info("Subscriber {} connection state: {}", self->ssrc, stream.str());
            });

        peer_connection->onGatheringStateChange(
            [weak_self](rtc::PeerConnection::GatheringState state)
            {
                if (state != rtc::PeerConnection::GatheringState::Complete)
                {
                    return;
                }

                auto self = weak_self.lock();

                if (!self || self->closed.load())
                {
                    return;
                }

                try
                {
                    auto description = self->peer_connection->localDescription();

                    if (description && self->on_description)
                    {
                        self->on_description(std::string(description.value()));
                    }
                }
                catch (const std::exception &error)
                {
                    spdlog::error("Subscriber description callback failed: {}", error.what());
                }
            });

        video_track->onOpen(
            [weak_self]()
            {
                if (auto self = weak_self.lock())
                {
                    spdlog::info("Subscriber {} video track opened", self->ssrc);
                }
            });

        video_track->onClosed(
            [weak_self]()
            {
                if (auto self = weak_self.lock())
                {
                    spdlog::info("Subscriber {} video track closed", self->ssrc);
                }
            });
    }

    bool send_packet(const rtc::binary &packet)
    {
        if (packet.size() <= sizeof(rtc::RtpHeader))
        {
            return false;
        }

        if (rtc::IsRtcp(packet))
        {
            return false;
        }

        rtc::RtpHeader header{};

        std::memcpy(&header, packet.data(), sizeof(header));

        if (header.version() != 2 || header.payloadType() != payload_type || header.padding() ||
            header.extension() || header.csrcCount() != 0)
        {
            return false;
        }

        std::lock_guard lock(send_mutex);

        if (closed.load() || !video_track->isOpen())
        {
            return false;
        }

        rtc::binary outgoing = packet;

        header.setSsrc(ssrc);

        std::memcpy(outgoing.data(), &header, sizeof(header));

        try
        {
            return video_track->send(std::move(outgoing));
        }
        catch (const std::exception &error)
        {
            spdlog::debug("Subscriber {} packet send failed: {}", ssrc, error.what());

            return false;
        }
    }

    void close()
    {
        if (closed.exchange(true))
        {
            return;
        }

        // Wait for any active outgoing packet operation.
        {
            std::lock_guard lock(send_mutex);
        }

        if (video_track && !video_track->isClosed())
        {
            video_track->close();
        }

        if (peer_connection)
        {
            peer_connection->close();
        }
    }
};

media_subscriber::media_subscriber(description_callback on_description)
    : impl_(std::make_shared<implementation>(std::move(on_description)))
{
    impl_->initialize(impl_);
}

media_subscriber::~media_subscriber()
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

void media_subscriber::start()
{
    if (impl_->closed.load())
    {
        throw std::runtime_error("Subscriber is closed");
    }

    impl_->peer_connection->setLocalDescription(rtc::Description::Type::Offer);
}

void media_subscriber::set_remote_description(const std::string &sdp)
{
    if (impl_->closed.load())
    {
        throw std::runtime_error("Subscriber is closed");
    }

    impl_->peer_connection->setRemoteDescription(rtc::Description(sdp, "answer"));
}

bool media_subscriber::is_open() const
{
    return !impl_->closed.load() && impl_->video_track->isOpen();
}

bool media_subscriber::is_closed() const
{
    const auto state = impl_->peer_connection->state();

    return impl_->closed.load() || impl_->video_track->isClosed() ||
           state == rtc::PeerConnection::State::Closed ||
           state == rtc::PeerConnection::State::Failed;
}

bool media_subscriber::send_packet(const rtc::binary &packet) { return impl_->send_packet(packet); }

void media_subscriber::close() { impl_->close(); }

} // namespace hush
