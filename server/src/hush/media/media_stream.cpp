#include <hush/media/media_stream.hpp>

#include <spdlog/spdlog.h>

#include <atomic>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hush
{

struct media_stream::implementation
{
    std::unique_ptr<media_publisher> publisher;

    std::unordered_map<std::string, std::shared_ptr<media_subscriber>> subscribers;

    mutable std::mutex mutex;
    std::atomic<bool> closed{false};

    mutable std::mutex statistics_mutex;
    stream_statistics_snapshot statistics;

    void initialize(const std::shared_ptr<implementation> &self,
                    media_publisher::description_callback on_description)
    {
        std::weak_ptr<implementation> weak_self = self;

        publisher = std::make_unique<media_publisher>(
            [weak_self](rtc::binary packet)
            {
                if (auto self = weak_self.lock())
                {
                    self->forward_packet(packet);
                }
            },
            std::move(on_description));
    }

    void forward_packet(const rtc::binary &packet)
    {
        if (closed.load())
            return;

        std::vector<std::shared_ptr<media_subscriber>> snapshot;

        {
            std::scoped_lock lock(mutex);

            if (closed.load())
                return;

            snapshot.reserve(subscribers.size());

            for (const auto &[id, subscriber] : subscribers)
            {
                snapshot.push_back(subscriber);
            }
        }

        std::uint64_t forwarding_attempts = 0;
        std::uint64_t skipped_not_open    = 0;
        std::uint64_t forwarding_failures = 0;

        for (const auto &subscriber : snapshot)
        {
            if (closed.load())
                break;

            if (!subscriber->is_open())
            {
                ++skipped_not_open;
                continue;
            }

            ++forwarding_attempts;

            try
            {
                if (!subscriber->send_packet(packet))
                {
                    ++forwarding_failures;
                }
            }
            catch (const std::exception &e)
            {
                ++forwarding_failures;

                spdlog::debug("Failed to forward packet: {}", e.what());
            }
        }

        {
            std::scoped_lock lock(statistics_mutex);

            ++statistics.received_packets;
            statistics.received_bytes += packet.size();
            statistics.forwarding_attempts += forwarding_attempts;
            statistics.skipped_not_open += skipped_not_open;
            statistics.forwarding_failures += forwarding_failures;
        }
    }

    std::shared_ptr<media_subscriber>
    add_subscriber(const std::string &id, media_subscriber::description_callback on_description)
    {
        if (id.empty())
        {
            throw std::invalid_argument("Subscriber ID cannot be empty");
        }

        if (closed.load())
        {
            throw std::runtime_error("Media stream is closed");
        }

        auto subscriber = std::make_shared<media_subscriber>(std::move(on_description));

        {
            std::lock_guard lock(mutex);

            if (closed.load())
            {
                throw std::runtime_error("Media stream is closed");
            }

            const auto [iterator, inserted] = subscribers.emplace(id, subscriber);

            if (!inserted)
            {
                throw std::runtime_error("Subscriber already exists: " + id);
            }
        }

        spdlog::info("Added media subscriber: {}", id);

        return subscriber;
    }

    bool remove_subscriber(const std::string &id)
    {
        std::shared_ptr<media_subscriber> subscriber;

        {
            std::lock_guard lock(mutex);

            auto iterator = subscribers.find(id);

            if (iterator == subscribers.end())
            {
                return false;
            }

            subscriber = std::move(iterator->second);

            subscribers.erase(iterator);
        }

        subscriber->close();

        spdlog::info("Removed media subscriber: {}", id);

        return true;
    }

    std::size_t remove_closed_subscribers()
    {
        std::vector<std::shared_ptr<media_subscriber>> removed;

        {
            std::lock_guard lock(mutex);

            auto iterator = subscribers.begin();

            while (iterator != subscribers.end())
            {
                if (iterator->second->is_closed())
                {
                    spdlog::info("Removing closed media subscriber: {}", iterator->first);

                    removed.push_back(std::move(iterator->second));

                    iterator = subscribers.erase(iterator);
                }
                else
                {
                    ++iterator;
                }
            }
        }

        for (const auto &subscriber : removed)
        {
            subscriber->close();
        }

        return removed.size();
    }

    std::size_t subscriber_count() const
    {
        std::lock_guard lock(mutex);

        return subscribers.size();
    }

    void close()
    {
        if (closed.exchange(true))
        {
            return;
        }

        decltype(subscribers) removed;

        {
            std::lock_guard lock(mutex);

            removed.swap(subscribers);
        }

        if (publisher)
        {
            try
            {
                publisher->close();
            }
            catch (const std::exception &error)
            {
                spdlog::error("Publisher shutdown failed: {}", error.what());
            }
        }

        for (const auto &[id, subscriber] : removed)
        {
            try
            {
                subscriber->close();
            }
            catch (const std::exception &error)
            {
                spdlog::error("Subscriber {} shutdown failed: {}", id, error.what());
            }
        }

        spdlog::info("Media stream closed");
    }

    std::shared_ptr<media_subscriber> find_subscriber(const std::string &id) const
    {
        std::lock_guard lock(mutex);

        const auto it = subscribers.find(id);

        if (it == subscribers.end())
            return nullptr;

        return it->second;
    }
};

media_stream::media_stream(media_publisher::description_callback on_description)
    : impl_(std::make_shared<implementation>())
{
    impl_->initialize(impl_, std::move(on_description));
}

media_stream::~media_stream()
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

void media_stream::set_publisher_description(const std::string &sdp)
{
    if (impl_->closed.load())
    {
        throw std::runtime_error("Media stream is closed");
    }

    impl_->publisher->set_remote_description(sdp);
}

bool media_stream::is_publisher_closed() const
{
    return impl_->closed.load() || impl_->publisher->is_closed();
}

rtc::PeerConnection::State media_stream::publisher_connection_state() const
{
    return impl_->publisher->connection_state();
}

bool media_stream::is_publisher_open() const
{
    return !impl_->closed.load() && impl_->publisher->is_open();
}

std::shared_ptr<media_subscriber>
media_stream::add_subscriber(const std::string &id,
                             media_subscriber::description_callback on_description)
{
    return impl_->add_subscriber(id, std::move(on_description));
}

bool media_stream::remove_subscriber(const std::string &id) { return impl_->remove_subscriber(id); }

std::size_t media_stream::remove_closed_subscribers() { return impl_->remove_closed_subscribers(); }

std::size_t media_stream::subscriber_count() const { return impl_->subscriber_count(); }

bool media_stream::request_keyframe()
{
    if (impl_->closed.load())
    {
        return false;
    }

    return impl_->publisher->request_keyframe();
}

void media_stream::close() { impl_->close(); }

rtp_statistics_snapshot media_stream::publisher_statistics() const
{
    return impl_->publisher->statistics();
}

stream_statistics_snapshot media_stream::statistics() const
{
    std::scoped_lock lock(impl_->statistics_mutex);

    return impl_->statistics;
}

std::vector<subscriber_statistics_entry> media_stream::subscriber_statistics() const
{
    std::vector<std::pair<std::string, std::shared_ptr<media_subscriber>>> snapshot;

    {
        std::scoped_lock lock(impl_->mutex);

        snapshot.reserve(impl_->subscribers.size());

        for (const auto &[id, subscriber] : impl_->subscribers)
        {
            snapshot.emplace_back(id, subscriber);
        }
    }

    std::vector<subscriber_statistics_entry> result;

    result.reserve(snapshot.size());

    for (const auto &[id, subscriber] : snapshot)
    {
        result.push_back({
            .id         = id,
            .is_open    = subscriber->is_open(),
            .statistics = subscriber->statistics(),
        });
    }

    return result;
}

std::shared_ptr<media_subscriber> media_stream::find_subscriber(const std::string &id) const
{
    return impl_->find_subscriber(id);
}

} // namespace hush
