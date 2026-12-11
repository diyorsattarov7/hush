#include <hush/media/media_publisher.hpp>
#include <hush/media/rtp_statistics_handler.hpp>

#include <spdlog/spdlog.h>

#include <atomic>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace hush
{

struct media_publisher::implementation
{
    std::shared_ptr<rtc::PeerConnection> peer_connection;
    std::shared_ptr<rtc::Track> video_track;
    std::shared_ptr<rtp_statistics> statistics = std::make_shared<rtp_statistics>();

    packet_callback on_packet;
    description_callback on_description;

    mutable std::mutex mutex;
    std::atomic<bool> closed{false};

    implementation(packet_callback packet_handler, description_callback description_handler)
        : on_packet(std::move(packet_handler)), on_description(std::move(description_handler))
    {
        rtc::Configuration config;
        config.disableAutoNegotiation = true;

        peer_connection = std::make_shared<rtc::PeerConnection>(config);
    }

    void initialize(const std::shared_ptr<implementation> &self)
    {
        std::weak_ptr<implementation> weak_self = self;

        peer_connection->onStateChange(
            [](rtc::PeerConnection::State state)
            {
                std::ostringstream stream;
                stream << state;

                spdlog::info("Publisher connection state: {}", stream.str());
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
                    spdlog::error("Publisher description callback failed: {}", error.what());
                }
            });

        peer_connection->onTrack(
            [weak_self](std::shared_ptr<rtc::Track> track)
            {
                auto self = weak_self.lock();

                if (!self || self->closed.load())
                {
                    return;
                }

                try
                {
                    self->accept_track(std::move(track), weak_self);
                }
                catch (const std::exception &error)
                {
                    spdlog::error("Failed to accept publisher track: {}", error.what());
                }
            });
    }

    void accept_track(std::shared_ptr<rtc::Track> track,
                      const std::weak_ptr<implementation> &weak_self)
    {
        std::unique_lock lock(mutex);

        if (closed.load() || video_track)
        {
            lock.unlock();
            track->close();
            return;
        }

        if (track->description().type() != "video")
        {
            lock.unlock();

            spdlog::warn("Rejecting non-video publisher track");

            track->close();
            return;
        }

        auto statistics_handler = std::make_shared<rtp_statistics_handler>(
            statistics, rtp_statistics_direction::incoming);

        statistics_handler->addToChain(std::make_shared<rtc::RtcpReceivingSession>());

        track->setMediaHandler(statistics_handler);

        track->onOpen([] { spdlog::info("Publisher video track opened"); });

        track->onClosed([] { spdlog::info("Publisher video track closed"); });

        track->onMessage(
            [weak_self](rtc::binary packet)
            {
                auto self = weak_self.lock();

                if (!self || self->closed.load())
                {
                    return;
                }

                if (packet.size() < 12)
                {
                    return;
                }

                try
                {
                    if (self->on_packet)
                    {
                        self->on_packet(std::move(packet));
                    }
                }
                catch (const std::exception &error)
                {
                    spdlog::error("Publisher packet callback failed: {}", error.what());
                }
            },
            nullptr);

        video_track = std::move(track);

        spdlog::info("Publisher video track accepted");
    }

    std::shared_ptr<rtc::Track> get_track() const
    {
        std::lock_guard lock(mutex);
        return video_track;
    }

    void close()
    {
        if (closed.exchange(true))
        {
            return;
        }

        std::shared_ptr<rtc::Track> track;

        {
            std::lock_guard lock(mutex);
            track = std::move(video_track);
        }

        if (track && !track->isClosed())
        {
            track->close();
        }

        if (peer_connection)
        {
            peer_connection->close();
        }
    }
};

media_publisher::media_publisher(packet_callback on_packet, description_callback on_description)
    : impl_(std::make_shared<implementation>(std::move(on_packet), std::move(on_description)))
{
    impl_->initialize(impl_);
}

media_publisher::~media_publisher()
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

void media_publisher::set_remote_description(const std::string &sdp)
{
    if (impl_->closed.load())
    {
        throw std::runtime_error("Publisher is closed");
    }

    impl_->peer_connection->setRemoteDescription(rtc::Description(sdp, "offer"));

    impl_->peer_connection->setLocalDescription(rtc::Description::Type::Answer);
}

rtc::PeerConnection::State media_publisher::connection_state() const
{
    return impl_->peer_connection->state();
}

bool media_publisher::is_closed() const
{
    const auto state = connection_state();
    const auto track = impl_->get_track();
    return impl_->closed.load() || (track && track->isClosed()) ||
           state == rtc::PeerConnection::State::Closed ||
           state == rtc::PeerConnection::State::Failed;
}

bool media_publisher::is_open() const
{
    if (impl_->closed.load())
    {
        return false;
    }

    auto track = impl_->get_track();

    return track && track->isOpen();
}

bool media_publisher::request_keyframe()
{
    if (impl_->closed.load())
    {
        return false;
    }

    auto track = impl_->get_track();

    if (!track || !track->isOpen())
    {
        return false;
    }

    return track->requestKeyframe();
}

void media_publisher::close() { impl_->close(); }

rtp_statistics_snapshot media_publisher::statistics() const
{
    return impl_->statistics->snapshot();
}

} // namespace hush
