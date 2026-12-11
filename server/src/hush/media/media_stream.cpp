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
        {
            return;
        }

        std::vector<std::shared_ptr<media_subscriber>> snapshot;

        {
            std::lock_guard lock(mutex);

            if (closed.load())
            {
                return;
            }

            snapshot.reserve(subscribers.size());

            for (const auto &[id, subscriber] : subscribers)
            {
                snapshot.push_back(subscriber);
            }
        }

        for (const auto &subscriber : snapshot)
        {
            if (closed.load())
            {
                break;
            }

            try
            {
                if (subscriber->is_open())
                {
                    subscriber->send_packet(packet);
                }
            }
            catch (const std::exception &error)
            {
                spdlog::debug("Media forwarding failed: {}", error.what());
            }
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

} // namespace hush
