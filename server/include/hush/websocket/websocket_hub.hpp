#ifndef HUSH_WEBSOCKET_HUB_HPP
#define HUSH_WEBSOCKET_HUB_HPP

#include <beauty/request.hpp>
#include <beauty/websocket_context.hpp>

#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

namespace beauty
{
class websocket_session;
}

namespace hush
{

class websocket_hub
{
public:
    bool add(const beauty::ws_context &ctx);
    void remove(const beauty::ws_context &ctx);

    bool send(std::string_view uuid, std::string_view message);

    bool close(std::string_view uuid);
    void close_all();

    bool contains(std::string_view uuid) const;
    std::size_t size() const;

private:
    mutable std::mutex mutex_;

    std::unordered_map<std::string, std::shared_ptr<beauty::websocket_session>> clients_;
};

} // namespace hush

#endif
