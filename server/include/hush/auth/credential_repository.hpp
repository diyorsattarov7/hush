#ifndef HUSH_AUTH_CREDENTIAL_REPOSITORY_HPP
#define HUSH_AUTH_CREDENTIAL_REPOSITORY_HPP

#include <hush/auth/credential.hpp>

#include <sqlite3.h>

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace hush::auth
{
enum class principal_type
{
    device,
    viewer
};

struct principal
{
    principal_type type;
    std::string id;
    std::string name;
    credential_hash token_hash;
};

struct database_deleter
{
    void operator()(sqlite3 *database) const noexcept;
};

using database_ptr = std::unique_ptr<sqlite3, database_deleter>;

class credential_repository
{
public:
    explicit credential_repository(const std::filesystem::path &database_path,
                                   const std::filesystem::path &migrations_path);

    void create_device(std::string_view id, std::string_view name);

    void create_viewer(std::string_view id, std::string_view name);

    [[nodiscard]] std::string issue_credential(principal_type type, std::string_view id);

    [[nodiscard]] std::optional<principal> authenticate(std::string_view token) const;

    [[nodiscard]] bool is_credential_active(const credential_hash &token_hash) const;

    [[nodiscard]] bool revoke_credential(const credential_hash &token_hash);

    void grant_access(std::string_view viewer_id, std::string_view device_id);

    void revoke_access(std::string_view viewer_id, std::string_view device_id);

    [[nodiscard]] bool has_access(std::string_view viewer_id, std::string_view device_id) const;

private:
    void migrate(const std::filesystem::path &migrations_path);

    database_ptr database_;
    mutable std::mutex mutex_;
};
} // namespace hush::auth

#endif // HUSH_AUTH_CREDENTIAL_REPOSITORY_HPP
