#ifndef HUSH_MEDIA_SUBSCRIBER_HPP
#define HUSH_MEDIA_SUBSCRIBER_HPP

#include <rtc/rtc.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace hush
{

struct subscriber_statistics_snapshot
{
    std::uint64_t attempted_packets    = 0;
    std::uint64_t accepted_packets     = 0;
    std::uint64_t accepted_bytes       = 0;
    std::uint64_t short_packets        = 0;
    std::uint64_t rtcp_packets         = 0;
    std::uint64_t invalid_version      = 0;
    std::uint64_t invalid_payload_type = 0;
    std::uint64_t unsupported_headers  = 0;
    std::uint64_t not_open_packets     = 0;
    std::uint64_t failed_packets       = 0;
    std::uint64_t exceptions           = 0;
};

class media_subscriber
{
public:
    using description_callback = std::function<void(std::string)>;

    explicit media_subscriber(description_callback on_description);

    ~media_subscriber();

    media_subscriber(const media_subscriber &)            = delete;
    media_subscriber &operator=(const media_subscriber &) = delete;

    media_subscriber(media_subscriber &&)            = delete;
    media_subscriber &operator=(media_subscriber &&) = delete;

    void start();

    void set_remote_description(const std::string &sdp);

    bool is_open() const;

    rtc::PeerConnection::State connection_state() const;

    bool is_closed() const;

    bool send_packet(const rtc::binary &packet);

    void close();

    [[nodiscard]]
    subscriber_statistics_snapshot statistics() const;

private:
    struct implementation;

    std::shared_ptr<implementation> impl_;
};

} // namespace hush

#endif
