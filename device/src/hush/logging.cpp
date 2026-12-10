#include <hush/logging.hpp>

#include <rtc/rtc.hpp>
#include <spdlog/spdlog.h>

extern "C"
{
#include <libavutil/log.h>
}

#include <cstdarg>
#include <string>

namespace hush
{

namespace
{

void ffmpeg_log_callback(void *context, int level, const char *format, va_list args)
{
    if (level > av_log_get_level())
        return;

    try
    {
        char buffer[4096]{};
        int print_prefix = 1;

        av_log_format_line2(context, level, format, args, buffer, sizeof(buffer), &print_prefix);

        std::string message(buffer);

        while (!message.empty() && (message.back() == '\n' || message.back() == '\r'))
            message.pop_back();

        if (message.empty())
            return;

        if (level <= AV_LOG_FATAL)
            spdlog::critical("[ffmpeg] {}", message);
        else if (level <= AV_LOG_ERROR)
            spdlog::error("[ffmpeg] {}", message);
        else if (level <= AV_LOG_WARNING)
            spdlog::warn("[ffmpeg] {}", message);
        else if (level <= AV_LOG_INFO)
            spdlog::info("[ffmpeg] {}", message);
        else if (level <= AV_LOG_DEBUG)
            spdlog::debug("[ffmpeg] {}", message);
        else
            spdlog::trace("[ffmpeg] {}", message);
    }
    catch (...)
    {
        // Exceptions must not propagate through the C callback.
    }
}

void rtc_log_callback(rtc::LogLevel level, std::string message)
{
    switch (level)
    {
        case rtc::LogLevel::Fatal:
            spdlog::critical("[rtc] {}", message);
            break;

        case rtc::LogLevel::Error:
            spdlog::error("[rtc] {}", message);
            break;

        case rtc::LogLevel::Warning:
            spdlog::warn("[rtc] {}", message);
            break;

        case rtc::LogLevel::Info:
            spdlog::info("[rtc] {}", message);
            break;

        case rtc::LogLevel::Debug:
            spdlog::debug("[rtc] {}", message);
            break;

        case rtc::LogLevel::Verbose:
            spdlog::trace("[rtc] {}", message);
            break;

        default:
            break;
    }
}

} // namespace

void init_logging()
{
    spdlog::set_level(spdlog::level::debug);
    spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");

    av_log_set_level(AV_LOG_INFO);
    av_log_set_callback(ffmpeg_log_callback);

    rtc::InitLogger(rtc::LogLevel::Info, rtc_log_callback);
}

} // namespace hush
