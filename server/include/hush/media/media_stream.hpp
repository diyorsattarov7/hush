#ifndef HUSH_MEDIA_STREAM_HPP
#define HUSH_MEDIA_STREAM_HPP

#include <hush/media/media_publisher.hpp>
#include <hush/media/media_subscriber.hpp>

#include <cstddef>
#include <memory>
#include <string>

namespace hush
{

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

    std::shared_ptr<media_subscriber>
    add_subscriber(const std::string &id, media_subscriber::description_callback on_description);

    bool remove_subscriber(const std::string &id);

    std::size_t remove_closed_subscribers();

    std::size_t subscriber_count() const;

    bool request_keyframe();

    void close();

private:
    struct implementation;

    std::shared_ptr<implementation> impl_;
};

} // namespace hush

#endif
