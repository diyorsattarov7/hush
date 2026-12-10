#ifndef HUSH_CAMERA_CAPTURE_HPP
#define HUSH_CAMERA_CAPTURE_HPP

#include <hush/video/ffmpeg_types.hpp>

#include <chrono>
#include <cstdint>
#include <memory>

namespace hush
{

struct camera_config
{
    int width                 = 1920;
    int height                = 1080;
    int frame_rate            = 30;
    unsigned int buffer_count = 4;
};

class camera_capture
{
public:
    explicit camera_capture(const camera_config &config);

    ~camera_capture();

    camera_capture(const camera_capture &)            = delete;
    camera_capture &operator=(const camera_capture &) = delete;

    camera_capture(camera_capture &&)            = delete;
    camera_capture &operator=(camera_capture &&) = delete;

    void start();
    void stop();

    bool read_frame(AVFrame *frame, std::uint64_t &timestamp_ns,
                    std::chrono::milliseconds timeout = std::chrono::milliseconds(1000));

private:
    struct implementation;

    std::unique_ptr<implementation> impl_;
};

} // namespace hush

#endif // HUSH_CAMERA_CAPTURE_HPP
