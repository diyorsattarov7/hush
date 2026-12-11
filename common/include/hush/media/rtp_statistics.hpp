#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace hush
{

struct rtp_statistics_snapshot
{
    std::uint64_t packets           = 0;
    std::uint64_t bytes             = 0;
    std::uint64_t unique_packets    = 0;
    std::uint64_t missing_packets   = 0;
    std::uint64_t duplicate_packets = 0;
    std::uint64_t reordered_packets = 0;
    std::uint64_t too_old_packets   = 0;
    std::uint64_t invalid_packets   = 0;
};

class rtp_statistics
{
public:
    void observe(std::uint16_t sequence, std::size_t bytes)
    {
        std::lock_guard lock(mutex_);

        ++statistics_.packets;
        statistics_.bytes += bytes;

        if (!initialized_)
        {
            initialized_      = true;
            highest_sequence_ = sequence;
            first_sequence_   = sequence;

            remember(highest_sequence_);

            ++statistics_.unique_packets;
            return;
        }

        const auto previous_sequence = static_cast<std::uint16_t>(highest_sequence_);

        const auto difference = static_cast<std::uint16_t>(sequence - previous_sequence);

        const std::int64_t delta = difference < 32768
                                       ? static_cast<std::int64_t>(difference)
                                       : static_cast<std::int64_t>(difference) - 65536;

        const auto extended_sequence = highest_sequence_ + delta;

        if (extended_sequence > highest_sequence_)
        {
            statistics_.missing_packets += static_cast<std::uint64_t>(delta - 1);

            highest_sequence_ = extended_sequence;

            remember(extended_sequence);

            ++statistics_.unique_packets;
            return;
        }

        if (extended_sequence < first_sequence_ ||
            highest_sequence_ - extended_sequence >= static_cast<std::int64_t>(window_size))
        {
            ++statistics_.too_old_packets;
            return;
        }

        if (contains(extended_sequence))
        {
            ++statistics_.duplicate_packets;
            return;
        }

        remember(extended_sequence);

        ++statistics_.unique_packets;
        ++statistics_.reordered_packets;

        if (statistics_.missing_packets > 0)
        {
            --statistics_.missing_packets;
        }
    }

    void observe_invalid()
    {
        std::lock_guard lock(mutex_);
        ++statistics_.invalid_packets;
    }

    [[nodiscard]]
    rtp_statistics_snapshot snapshot() const
    {
        std::lock_guard lock(mutex_);
        return statistics_;
    }

private:
    static constexpr std::size_t window_size = 4096;

    struct sequence_entry
    {
        std::int64_t sequence = 0;
        bool occupied         = false;
    };

    [[nodiscard]]
    static std::size_t index(std::int64_t sequence)
    {
        return static_cast<std::uint64_t>(sequence) % window_size;
    }

    [[nodiscard]]
    bool contains(std::int64_t sequence) const
    {
        const auto &entry = window_[index(sequence)];

        return entry.occupied && entry.sequence == sequence;
    }

    void remember(std::int64_t sequence)
    {
        window_[index(sequence)] = {.sequence = sequence, .occupied = true};
    }

    mutable std::mutex mutex_;

    rtp_statistics_snapshot statistics_;

    std::array<sequence_entry, window_size> window_{};

    std::int64_t first_sequence_   = 0;
    std::int64_t highest_sequence_ = 0;

    bool initialized_ = false;
};

} // namespace hush
