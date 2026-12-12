#include <hush/auth/credential_repository.hpp>

#include <sys/stat.h>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
using namespace hush::auth;

constexpr std::string_view database_path   = "data/hush.db";
constexpr std::string_view migrations_path = "server/migrations";

void print_usage()
{
    std::cerr << "Usage: hush-admin <command> [arguments]\n\n"
              << "Commands:\n"
              << "  create-device <id> <name>\n"
              << "  create-viewer <id> <name>\n"
              << "  issue-device-token <id>\n"
              << "  issue-viewer-token <id>\n"
              << "  grant-access <viewer_id> <device_id>\n"
              << "  revoke-access <viewer_id> <device_id>\n"
              << "  revoke-token <hash>\n";
}

std::string encode_hash(const credential_hash &hash)
{
    constexpr std::string_view hex = "0123456789abcdef";

    std::string result(token_size, '\0');

    for (std::size_t i = 0; i < hash.size(); ++i)
    {
        result[i * 2]     = hex[hash[i] >> 4];
        result[i * 2 + 1] = hex[hash[i] & 0x0f];
    }

    return result;
}

credential_hash decode_hash(std::string_view value)
{
    if (!is_valid_token(value))
    {
        throw std::invalid_argument("Invalid credential hash");
    }

    const auto decode = [](char c) -> std::uint8_t
    { return static_cast<std::uint8_t>(c >= 'a' ? c - 'a' + 10 : c - '0'); };

    credential_hash hash{};

    for (std::size_t i = 0; i < hash.size(); ++i)
    {
        hash[i] = static_cast<std::uint8_t>((decode(value[i * 2]) << 4) | decode(value[i * 2 + 1]));
    }

    return hash;
}

void prepare_database_directory()
{
    // Restrict newly created database and SQLite auxiliary files.
    ::umask(S_IRWXG | S_IRWXO);

    std::filesystem::create_directories("data");

    std::filesystem::permissions("data", std::filesystem::perms::owner_all,
                                 std::filesystem::perm_options::replace);

    if (std::filesystem::exists(database_path))
    {
        std::filesystem::permissions(
            database_path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
            std::filesystem::perm_options::replace);
    }
}

void issue_token(credential_repository &repository, principal_type type, std::string_view id)
{
    const auto token = repository.issue_credential(type, id);
    const auto hash  = hash_token(token);

    std::cout << "Identity: " << id << '\n'
              << "Token:    " << token << '\n'
              << "Hash:     " << encode_hash(hash) << '\n'
              << "\nStore the token securely. "
              << "It cannot be recovered from the database.\n";
}
} // namespace

int main(int argc, char *argv[])
{
    if (argc < 2)
    {
        print_usage();
        return 1;
    }

    try
    {
        const std::string_view command = argv[1];

        const bool two_arguments = command == "create-device" || command == "create-viewer" ||
                                   command == "grant-access" || command == "revoke-access";

        const bool one_argument = command == "issue-device-token" ||
                                  command == "issue-viewer-token" || command == "revoke-token";

        if ((!two_arguments && !one_argument) || (two_arguments && argc != 4) ||
            (one_argument && argc != 3))
        {
            print_usage();
            return 1;
        }

        prepare_database_directory();

        credential_repository repository(database_path, migrations_path);

        if (command == "create-device")
        {
            repository.create_device(argv[2], argv[3]);
            std::cout << "Device created: " << argv[2] << '\n';
        }
        else if (command == "create-viewer")
        {
            repository.create_viewer(argv[2], argv[3]);
            std::cout << "Viewer created: " << argv[2] << '\n';
        }
        else if (command == "issue-device-token")
        {
            issue_token(repository, principal_type::device, argv[2]);
        }
        else if (command == "issue-viewer-token")
        {
            issue_token(repository, principal_type::viewer, argv[2]);
        }
        else if (command == "grant-access")
        {
            repository.grant_access(argv[2], argv[3]);
            std::cout << "Access granted\n";
        }
        else if (command == "revoke-access")
        {
            repository.revoke_access(argv[2], argv[3]);
            std::cout << "Access revoked\n";
        }
        else if (command == "revoke-token")
        {
            const auto hash = decode_hash(argv[2]);

            if (!repository.revoke_credential(hash))
            {
                std::cerr << "Credential not found or already revoked\n";
                return 1;
            }

            std::cout << "Credential revoked\n";
        }

        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
