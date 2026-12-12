#include <hush/logging.hpp>

#ifdef HUSH_HAS_LIBCAMERA
#include <libcamera/logging.h>
#endif

#include <rtc/rtc.hpp>
#include <spdlog/spdlog.h>

extern "C"
{
#include <libavutil/log.h>
}

#include <cstdarg>
#include <mutex>
#include <ostream>
#include <streambuf>
#include <string>
#include <string_view>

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

#ifdef HUSH_HAS_LIBCAMERA

void forward_libcamera_log(std::string_view message)
{
    using namespace spdlog::level;

    auto level = info;

    const auto timestamp_end = message.find(']');

    if (timestamp_end != std::string_view::npos)
    {
        const auto thread_end = message.find(']', timestamp_end + 1);

        if (thread_end != std::string_view::npos)
        {
            auto payload = message.substr(thread_end + 1);

            const auto start = payload.find_first_not_of(" \t");

            if (start != std::string_view::npos)
            {
                payload.remove_prefix(start);

                const auto separator = payload.find_first_of(" \t");

                if (separator != std::string_view::npos)
                {
                    const auto severity = payload.substr(0, separator);

                    bool recognized = true;

                    if (severity == "DEBUG")
                        level = debug;
                    else if (severity == "INFO")
                        level = info;
                    else if (severity == "WARN")
                        level = warn;
                    else if (severity == "ERROR")
                        level = err;
                    else if (severity == "FATAL")
                        level = critical;
                    else
                        recognized = false;

                    if (recognized)
                    {
                        const auto body = payload.find_first_not_of(" \t", separator);

                        if (body != std::string_view::npos)
                            message = payload.substr(body);
                    }
                }
            }
        }
    }

    spdlog::log(level, "[libcamera] {}", message);
}

class libcamera_log_buffer final : public std::streambuf
{
protected:
    int_type overflow(int_type character) override
    {
        if (traits_type::eq_int_type(character, traits_type::eof()))
            return traits_type::not_eof(character);

        const char value = traits_type::to_char_type(character);

        std::lock_guard lock(mutex_);

        append(value);

        return character;
    }

    std::streamsize xsputn(const char *data, std::streamsize size) override
    {
        std::lock_guard lock(mutex_);

        for (std::streamsize i = 0; i < size; ++i)
            append(data[i]);

        return size;
    }

    int sync() override
    {
        std::lock_guard lock(mutex_);

        flush_line();

        return 0;
    }

private:
    void append(char character)
    {
        if (character == '\n')
            flush_line();
        else if (character != '\r')
            buffer_.push_back(character);
    }

    void flush_line()
    {
        if (buffer_.empty())
            return;

        try
        {
            forward_libcamera_log(buffer_);
        }
        catch (...)
        {
            // Logging failures must not escape into libcamera.
        }

        buffer_.clear();
    }

    std::mutex mutex_;
    std::string buffer_;
};

class libcamera_log_redirect
{
public:
    libcamera_log_redirect()
    {
        registered_ = libcamera::logSetStream(&stream_, false) == 0;

        if (!registered_)
            spdlog::warn("Failed to redirect libcamera logging");
    }

    ~libcamera_log_redirect()
    {
        if (registered_)
            libcamera::logSetTarget(libcamera::LoggingTargetNone);
    }

    libcamera_log_redirect(const libcamera_log_redirect &)            = delete;
    libcamera_log_redirect &operator=(const libcamera_log_redirect &) = delete;

private:
    libcamera_log_buffer buffer_;
    std::ostream stream_{&buffer_};
    bool registered_ = false;
};

#endif

} // namespace

struct logging_context::implementation
{
#ifdef HUSH_HAS_LIBCAMERA
    libcamera_log_redirect camera_redirect;
#endif
};

logging_context::logging_context()
{
    spdlog::set_level(spdlog::level::debug);
    spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");

    av_log_set_level(AV_LOG_INFO);
    av_log_set_callback(ffmpeg_log_callback);

    rtc::InitLogger(rtc::LogLevel::Info, rtc_log_callback);

    impl_ = std::make_unique<implementation>();
}

logging_context::~logging_context() = default;

} // namespace hush
