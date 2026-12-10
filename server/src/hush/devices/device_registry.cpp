#include <hush/devices/device_registry.hpp>

#include <utility>

namespace hush
{

bool device_registry::add(device value)
{
    if (value.id.empty() || value.connection_id.empty())
        return false;

    std::lock_guard lock(mutex_);

    if (devices_.contains(value.id))
        return false;

    for (const auto &entry : devices_)
    {
        if (entry.second.connection_id == value.connection_id)
            return false;
    }

    auto id = value.id;

    return devices_.try_emplace(std::move(id), std::move(value)).second;
}

std::optional<device> device_registry::remove_by_connection(std::string_view connection_id)
{
    std::lock_guard lock(mutex_);

    for (auto it = devices_.begin(); it != devices_.end(); ++it)
    {
        if (it->second.connection_id == connection_id)
        {
            auto value = std::move(it->second);

            devices_.erase(it);

            return value;
        }
    }

    return std::nullopt;
}

std::optional<device> device_registry::find(std::string_view device_id) const
{
    std::lock_guard lock(mutex_);

    auto it = devices_.find(std::string(device_id));

    if (it == devices_.end())
        return std::nullopt;

    return it->second;
}

std::optional<device> device_registry::find_by_connection(std::string_view connection_id) const
{
    std::lock_guard lock(mutex_);

    for (const auto &entry : devices_)
    {
        if (entry.second.connection_id == connection_id)
            return entry.second;
    }

    return std::nullopt;
}

std::vector<device> device_registry::list() const
{
    std::lock_guard lock(mutex_);

    std::vector<device> result;

    result.reserve(devices_.size());

    for (const auto &entry : devices_)
        result.push_back(entry.second);

    return result;
}

std::size_t device_registry::size() const
{
    std::lock_guard lock(mutex_);

    return devices_.size();
}

} // namespace hush
