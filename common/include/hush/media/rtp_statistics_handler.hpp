#pragma once

#include <hush/media/rtp_statistics.hpp>

#include <rtc/mediahandler.hpp>
#include <rtc/rtp.hpp>

#include <cstring>
#include <memory>
#include <stdexcept>
#include <utility>

namespace hush
{

enum class rtp_statistics_direction
{
    incoming,
    outgoing
};

class rtp_statistics_handler final : public rtc::MediaHandler
{
public:
    rtp_statistics_handler(std::shared_ptr<rtp_statistics> statistics,
                           rtp_statistics_direction direction)
        : statistics_(std::move(statistics)), direction_(direction)
    {
        if (!statistics_)
        {
            throw std::invalid_argument("RTP statistics cannot be null");
        }
    }

    void incoming(rtc::message_vector &messages, const rtc::message_callback &) override
    {
        if (direction_ == rtp_statistics_direction::incoming)
        {
            observe(messages);
        }
    }

    void outgoing(rtc::message_vector &messages, const rtc::message_callback &) override
    {
        if (direction_ == rtp_statistics_direction::outgoing)
        {
            observe(messages);
        }
    }

private:
    void observe(const rtc::message_vector &messages)
    {
        for (const auto &message : messages)
        {
            if (!message || message->type != rtc::Message::Binary)
            {
                continue;
            }

            if (message->size() < sizeof(rtc::RtpHeader))
            {
                statistics_->observe_invalid();
                continue;
            }

            if (rtc::IsRtcp(*message))
            {
                continue;
            }

            rtc::RtpHeader header{};

            std::memcpy(&header, message->data(), sizeof(header));

            if (header.version() != 2)
            {
                statistics_->observe_invalid();
                continue;
            }

            statistics_->observe(header.seqNumber(), message->size());
        }
    }

    std::shared_ptr<rtp_statistics> statistics_;
    rtp_statistics_direction direction_;
};

} // namespace hush
