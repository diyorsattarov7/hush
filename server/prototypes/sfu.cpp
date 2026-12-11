#include <hush/media/media_stream.hpp>

#include <rtc/rtc.hpp>
#include <spdlog/spdlog.h>

#include <chrono>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

namespace
{

std::mutex output_mutex;

std::string read_sdp()
{
    std::string sdp;
    std::string line;

    while (std::getline(std::cin, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }

        if (line == "END")
        {
            break;
        }

        if (!line.empty())
        {
            sdp += line + "\r\n";
        }
    }

    return sdp;
}

void print_description(const std::string &label, const std::string &sdp)
{
    std::lock_guard lock(output_mutex);

    std::cout << "\n--- " << label << " ---\n"
              << sdp << "\n--- END " << label << " ---\n"
              << std::endl;
}

void print_commands()
{
    std::cout << "\nAvailable commands:\n"
              << "  add <id>     Add a subscriber\n"
              << "  remove <id>  Remove a subscriber\n"
              << "  cleanup      Remove closed subscribers\n"
              << "  status       Display stream status\n"
              << "  keyframe     Request an upstream keyframe\n"
              << "  help         Display available commands\n"
              << "  quit         Shut down the SFU\n"
              << std::endl;
}

bool wait_for_publisher(const hush::media_stream &stream)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);

    while (!stream.is_publisher_open())
    {
        if (std::chrono::steady_clock::now() >= deadline)
        {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    return true;
}

void add_subscriber(hush::media_stream &stream, const std::string &id)
{
    auto subscriber = stream.add_subscriber(
        id, [id](std::string sdp) { print_description("SUBSCRIBER " + id + " SDP OFFER", sdp); });

    try
    {
        subscriber->start();

        std::cout << "Wait for the subscriber SDP offer.\n"
                  << "Paste the browser's SDP answer followed "
                  << "by a blank line:\n"
                  << std::endl;

        const auto sdp = read_sdp();

        if (sdp.empty())
        {
            stream.remove_subscriber(id);

            spdlog::warn("Empty SDP answer for subscriber {}", id);

            return;
        }

        subscriber->set_remote_description(sdp);

        spdlog::info("Subscriber {} negotiation started", id);
    }
    catch (...)
    {
        stream.remove_subscriber(id);
        throw;
    }
}

} // namespace

int main()
{
    spdlog::set_level(spdlog::level::debug);

    spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");

    rtc::InitLogger(rtc::LogLevel::Info,
                    [](rtc::LogLevel, std::string message) { spdlog::debug("[RTC] {}", message); });

    spdlog::info("Starting hush-sfu prototype");

    try
    {
        hush::media_stream stream([](std::string sdp)
                                  { print_description("PUBLISHER SDP ANSWER", sdp); });

        std::cout << "Paste the device's SDP offer followed "
                  << "by a blank line:\n"
                  << std::endl;

        const auto publisher_sdp = read_sdp();

        if (publisher_sdp.empty())
        {
            spdlog::error("Empty publisher SDP offer");
            return 1;
        }

        stream.set_publisher_description(publisher_sdp);

        spdlog::info("Waiting for publisher connection");

        if (!wait_for_publisher(stream))
        {
            spdlog::error("Publisher connection timed out");

            return 1;
        }

        spdlog::info("Publisher connected");

        print_commands();

        std::string line;

        while (true)
        {
            std::cout << "sfu> " << std::flush;

            if (!std::getline(std::cin, line))
            {
                break;
            }

            std::istringstream input(line);

            std::string command;
            std::string id;

            input >> command >> id;

            try
            {
                if (command == "add")
                {
                    if (id.empty())
                    {
                        spdlog::warn("Usage: add <id>");
                        continue;
                    }

                    add_subscriber(stream, id);
                }
                else if (command == "remove")
                {
                    if (id.empty())
                    {
                        spdlog::warn("Usage: remove <id>");
                        continue;
                    }

                    if (!stream.remove_subscriber(id))
                    {
                        spdlog::warn("Subscriber not found: {}", id);
                    }
                }
                else if (command == "cleanup")
                {
                    const auto removed = stream.remove_closed_subscribers();

                    spdlog::info("Removed {} closed subscribers", removed);
                }
                else if (command == "status")
                {
                    spdlog::info("Publisher: {} | Subscribers: {}",
                                 stream.is_publisher_open() ? "connected" : "disconnected",
                                 stream.subscriber_count());
                }
                else if (command == "keyframe")
                {
                    spdlog::info("Keyframe request: {}",
                                 stream.request_keyframe() ? "sent" : "failed");
                }
                else if (command == "help")
                {
                    print_commands();
                }
                else if (command == "quit")
                {
                    break;
                }
                else if (!command.empty())
                {
                    spdlog::warn("Unknown command: {}", command);
                }
            }
            catch (const std::exception &error)
            {
                spdlog::error("Command failed: {}", error.what());
            }
        }

        stream.close();
    }
    catch (const std::exception &error)
    {
        spdlog::critical("Fatal SFU error: {}", error.what());

        return 1;
    }

    spdlog::info("Hush SFU stopped");

    return 0;
}
