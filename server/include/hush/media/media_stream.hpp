#ifndef HUSH_MEDIA_STREAM_HPP
#define HUSH_MEDIA_STREAM_HPP

#include <hush/media/media_publisher.hpp>
#include <hush/media/media_subscriber.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hush
{

struct stream_statistics_snapshot
{
    std::uint64_t received_packets    = 0;
    std::uint64_t received_bytes      = 0;
    std::uint64_t forwarding_attempts = 0;
    std::uint64_t skipped_not_open    = 0;
    std::uint64_t forwarding_failures = 0;
};

struct subscriber_statistics_entry
{
    std::string id;
    bool is_open;
    subscriber_statistics_snapshot statistics;
};

class media_stream
{
public:
    explicit media_stream(media_publisher::description_callback on_description);

    ~media_stream();

    media_stream(const media_stream &)            = delete;
    media_stream &operator=(const media_stream &) = delete;

    media_stream(media_stream &&)            = delete;
    media_stream &operator=(media_stream &&) = delete;

    void set_publisher_description(const std::string &sdp);

    bool is_publisher_open() const;

    bool is_publisher_closed() const;

    rtc::PeerConnection::State publisher_connection_state() const;

    std::shared_ptr<media_subscriber>
    add_subscriber(const std::string &id, media_subscriber::description_callback on_description);

    bool remove_subscriber(const std::string &id);

    std::size_t remove_closed_subscribers();

    std::size_t subscriber_count() const;

    bool request_keyframe();

    void close();

    [[nodiscard]]
    rtp_statistics_snapshot publisher_statistics() const;

    [[nodiscard]]
    stream_statistics_snapshot statistics() const;

    [[nodiscard]]
    std::vector<subscriber_statistics_entry> subscriber_statistics() const;

    [[nodiscard]]
    std::shared_ptr<media_subscriber> find_subscriber(const std::string &id) const;

private:
    struct implementation;

    std::shared_ptr<implementation> impl_;
};

} // namespace hush

#endif
