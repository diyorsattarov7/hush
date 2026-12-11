#ifndef HUSH_MEDIA_PUBLISHER_HPP
#define HUSH_MEDIA_PUBLISHER_HPP

#include <hush/media/rtp_statistics.hpp>

#include <rtc/rtc.hpp>

#include <functional>
#include <memory>
#include <string>

namespace hush
{

class media_publisher
{
public:
    using packet_callback      = std::function<void(rtc::binary)>;
    using description_callback = std::function<void(std::string)>;

    media_publisher(packet_callback on_packet, description_callback on_description);

    ~media_publisher();

    media_publisher(const media_publisher &)            = delete;
    media_publisher &operator=(const media_publisher &) = delete;

    media_publisher(media_publisher &&)            = delete;
    media_publisher &operator=(media_publisher &&) = delete;

    void set_remote_description(const std::string &sdp);

    bool is_open() const;

    rtc::PeerConnection::State connection_state() const;

    bool is_closed() const;

    bool request_keyframe();

    void close();

    [[nodiscard]]
    rtp_statistics_snapshot statistics() const;

private:
    struct implementation;

    std::shared_ptr<implementation> impl_;
};

} // namespace hush

#endif
