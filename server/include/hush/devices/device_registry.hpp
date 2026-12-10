#ifndef HUSH_DEVICE_REGISTRY_HPP
#define HUSH_DEVICE_REGISTRY_HPP

#include <hush/devices/device.hpp>

#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace hush
{

class device_registry
{
public:
    bool add(device value);

    std::optional<device> remove_by_connection(std::string_view connection_id);

    std::optional<device> find(std::string_view device_id) const;

    std::optional<device> find_by_connection(std::string_view connection_id) const;

    std::vector<device> list() const;

    std::size_t size() const;

private:
    mutable std::mutex mutex_;

    std::unordered_map<std::string, device> devices_;
};

} // namespace hush

#endif
