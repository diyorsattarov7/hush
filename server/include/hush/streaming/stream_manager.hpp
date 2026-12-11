#ifndef HUSH_STREAM_MANAGER_HPP
#define HUSH_STREAM_MANAGER_HPP

#include <hush/streaming/publisher_session.hpp>
#include <hush/streaming/stream_session.hpp>

#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace hush
{

class stream_manager
{
public:
    bool add(stream_session session);

    std::optional<stream_session> find(std::string_view session_id) const;

    std::optional<stream_session> remove(std::string_view session_id);

    std::vector<stream_session> remove_by_connection(std::string_view connection_id);

    std::vector<stream_session> find_by_device(std::string_view device_id) const;

    std::vector<stream_session> find_by_viewer(std::string_view connection_id) const;

    bool transition(std::string_view session_id, stream_state expected, stream_state next);

    bool add_publisher(publisher_session publisher);

    std::optional<publisher_session> find_publisher(std::string_view publisher_id) const;

    std::optional<publisher_session> find_publisher_by_device(std::string_view device_id) const;

    std::optional<publisher_session> remove_publisher(std::string_view publisher_id);

    bool transition_publisher(std::string_view publisher_id, publisher_state expected,
                              publisher_state next);

    std::vector<stream_session> find_by_publisher(std::string_view publisher_id) const;

    std::size_t size() const;

    std::size_t publisher_count() const;

    std::vector<publisher_session> publishers() const;

    std::vector<stream_session> sessions() const;

private:
    mutable std::mutex mutex_;

    std::unordered_map<std::string, stream_session> sessions_;
    std::unordered_map<std::string, publisher_session> publishers_;
};

} // namespace hush

#endif
