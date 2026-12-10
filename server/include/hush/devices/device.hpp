#ifndef HUSH_DEVICE_HPP
#define HUSH_DEVICE_HPP

#include <string>
#include <unordered_set>

namespace hush
{

enum class device_type
{
    doorbell,
    camera
};

enum class device_capability
{
    video,
    audio_input,
    audio_output,
    motion_detection,
    person_detection,
    night_vision,
    doorbell_button,
    battery_status,
    pan_tilt_zoom
};

struct device
{
    std::string id;
    std::string name;
    std::string connection_id;

    device_type type = device_type::camera;

    std::unordered_set<device_capability> capabilities;

    bool supports(device_capability capability) const { return capabilities.contains(capability); }
};

} // namespace hush

#endif
