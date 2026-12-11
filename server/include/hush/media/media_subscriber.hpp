#ifndef HUSH_MEDIA_SUBSCRIBER_HPP
#define HUSH_MEDIA_SUBSCRIBER_HPP

#include <rtc/rtc.hpp>

#include <functional>
#include <memory>
#include <string>

namespace hush
{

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

    bool is_closed() const;

    bool send_packet(const rtc::binary &packet);

    void close();

private:
    struct implementation;

    std::shared_ptr<implementation> impl_;
};

} // namespace hush

#endif
