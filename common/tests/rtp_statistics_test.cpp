#include <hush/media/rtp_statistics.hpp>

#include <cassert>
#include <iostream>

namespace
{

void test_sequential_packets()
{
    hush::rtp_statistics statistics;

    statistics.observe(100, 1200);
    statistics.observe(101, 1200);
    statistics.observe(102, 1200);

    const auto result = statistics.snapshot();

    assert(result.packets == 3);
    assert(result.bytes == 3600);
    assert(result.unique_packets == 3);
    assert(result.missing_packets == 0);
    assert(result.duplicate_packets == 0);
    assert(result.reordered_packets == 0);
}

void test_missing_packets()
{
    hush::rtp_statistics statistics;

    statistics.observe(100, 1200);
    statistics.observe(104, 1200);

    const auto result = statistics.snapshot();

    assert(result.packets == 2);
    assert(result.unique_packets == 2);
    assert(result.missing_packets == 3);
}

void test_duplicate_packets()
{
    hush::rtp_statistics statistics;

    statistics.observe(100, 1200);
    statistics.observe(101, 1200);
    statistics.observe(101, 1200);

    const auto result = statistics.snapshot();

    assert(result.packets == 3);
    assert(result.unique_packets == 2);
    assert(result.duplicate_packets == 1);
    assert(result.missing_packets == 0);
}

void test_reordered_packets()
{
    hush::rtp_statistics statistics;

    statistics.observe(100, 1200);
    statistics.observe(103, 1200);

    assert(statistics.snapshot().missing_packets == 2);

    statistics.observe(101, 1200);

    assert(statistics.snapshot().missing_packets == 1);

    statistics.observe(102, 1200);

    const auto result = statistics.snapshot();

    assert(result.unique_packets == 4);
    assert(result.reordered_packets == 2);
    assert(result.missing_packets == 0);
}

void test_sequence_wraparound()
{
    hush::rtp_statistics statistics;

    statistics.observe(65534, 1200);
    statistics.observe(65535, 1200);
    statistics.observe(0, 1200);
    statistics.observe(1, 1200);

    const auto result = statistics.snapshot();

    assert(result.unique_packets == 4);
    assert(result.missing_packets == 0);
    assert(result.reordered_packets == 0);
    assert(result.duplicate_packets == 0);
}

void test_reordering_across_wraparound()
{
    hush::rtp_statistics statistics;

    statistics.observe(65534, 1200);
    statistics.observe(1, 1200);

    assert(statistics.snapshot().missing_packets == 2);

    statistics.observe(65535, 1200);
    statistics.observe(0, 1200);

    const auto result = statistics.snapshot();

    assert(result.unique_packets == 4);
    assert(result.reordered_packets == 2);
    assert(result.missing_packets == 0);
}

void test_duplicate_across_wraparound()
{
    hush::rtp_statistics statistics;

    statistics.observe(65535, 1200);
    statistics.observe(0, 1200);
    statistics.observe(65535, 1200);

    const auto result = statistics.snapshot();

    assert(result.unique_packets == 2);
    assert(result.duplicate_packets == 1);
    assert(result.missing_packets == 0);
}

void test_old_packets()
{
    hush::rtp_statistics statistics;

    statistics.observe(100, 1200);
    statistics.observe(5000, 1200);
    statistics.observe(100, 1200);

    const auto result = statistics.snapshot();

    assert(result.too_old_packets == 1);
    assert(result.unique_packets == 2);
    assert(result.missing_packets == 4899);
}

void test_invalid_packets()
{
    hush::rtp_statistics statistics;

    statistics.observe_invalid();
    statistics.observe_invalid();

    const auto result = statistics.snapshot();

    assert(result.invalid_packets == 2);
    assert(result.packets == 0);
    assert(result.unique_packets == 0);
}

void test_multiple_wraparounds()
{
    hush::rtp_statistics statistics;

    constexpr std::uint64_t packet_count = 200000;

    for (std::uint64_t i = 0; i < packet_count; ++i)
    {
        statistics.observe(static_cast<std::uint16_t>(i), 1200);
    }

    const auto result = statistics.snapshot();

    assert(result.packets == packet_count);
    assert(result.unique_packets == packet_count);
    assert(result.bytes == packet_count * 1200);
    assert(result.missing_packets == 0);
    assert(result.duplicate_packets == 0);
    assert(result.reordered_packets == 0);
}

} // namespace

int main()
{
    test_sequential_packets();
    test_missing_packets();
    test_duplicate_packets();
    test_reordered_packets();
    test_sequence_wraparound();
    test_reordering_across_wraparound();
    test_duplicate_across_wraparound();
    test_old_packets();
    test_invalid_packets();
    test_multiple_wraparounds();

    std::cout << "All 10 RTP statistics tests passed\n";

    return 0;
}
