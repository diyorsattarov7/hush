#include <hush/auth/credential_repository.hpp>

#include <fstream>
#include <iterator>
#include <stdexcept>

namespace
{
struct statement_deleter
{
    void operator()(sqlite3_stmt *statement) const noexcept { sqlite3_finalize(statement); }
};

using statement_ptr = std::unique_ptr<sqlite3_stmt, statement_deleter>;

[[noreturn]] void throw_database_error(sqlite3 *database)
{
    throw std::runtime_error(sqlite3_errmsg(database));
}

void execute(sqlite3 *database, const char *sql)
{
    if (sqlite3_exec(database, sql, nullptr, nullptr, nullptr) != SQLITE_OK)
    {
        throw_database_error(database);
    }
}

statement_ptr prepare(sqlite3 *database, const char *sql)
{
    sqlite3_stmt *raw_statement = nullptr;

    const auto result = sqlite3_prepare_v2(database, sql, -1, &raw_statement, nullptr);

    statement_ptr statement(raw_statement);

    if (result != SQLITE_OK)
    {
        throw_database_error(database);
    }

    return statement;
}

void bind_text(sqlite3_stmt *statement, int index, std::string_view value)
{
    if (sqlite3_bind_text64(statement, index, value.empty() ? "" : value.data(), value.size(),
                            SQLITE_TRANSIENT, SQLITE_UTF8) != SQLITE_OK)
    {
        throw_database_error(sqlite3_db_handle(statement));
    }
}

void bind_hash(sqlite3_stmt *statement, int index, const hush::auth::credential_hash &hash)
{
    if (sqlite3_bind_blob(statement, index, hash.data(), static_cast<int>(hash.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK)
    {
        throw_database_error(sqlite3_db_handle(statement));
    }
}

bool step(sqlite3_stmt *statement)
{
    const auto result = sqlite3_step(statement);

    if (result == SQLITE_ROW)
    {
        return true;
    }

    if (result == SQLITE_DONE)
    {
        return false;
    }

    throw_database_error(sqlite3_db_handle(statement));
}

std::string column_text(sqlite3_stmt *statement, int index)
{
    const auto *value = sqlite3_column_text(statement, index);

    if (!value)
    {
        throw std::runtime_error("Unexpected null database value");
    }

    return std::string(reinterpret_cast<const char *>(value),
                       static_cast<std::size_t>(sqlite3_column_bytes(statement, index)));
}

void validate_identity(std::string_view id, std::string_view name)
{
    if (id.empty() || name.empty() || id.find('\0') != std::string_view::npos ||
        name.find('\0') != std::string_view::npos)
    {
        throw std::invalid_argument("Invalid identity");
    }
}
} // namespace

namespace hush::auth
{
void database_deleter::operator()(sqlite3 *database) const noexcept { sqlite3_close_v2(database); }

credential_repository::credential_repository(const std::filesystem::path &database_path,
                                             const std::filesystem::path &migrations_path)
{
    sqlite3 *raw_database = nullptr;

    const auto result = sqlite3_open_v2(
        database_path.string().c_str(), &raw_database,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);

    database_.reset(raw_database);

    if (result != SQLITE_OK)
    {
        throw std::runtime_error(sqlite3_errstr(result));
    }

    if (sqlite3_busy_timeout(database_.get(), 5000) != SQLITE_OK)
    {
        throw_database_error(database_.get());
    }

    execute(database_.get(), "PRAGMA foreign_keys = ON;");
    execute(database_.get(), "PRAGMA journal_mode = WAL;");

    migrate(migrations_path);
}

void credential_repository::migrate(const std::filesystem::path &migrations_path)
{
    execute(database_.get(), "BEGIN IMMEDIATE;");

    try
    {
        int version = 0;

        {
            auto statement = prepare(database_.get(), "PRAGMA user_version;");

            if (!step(statement.get()))
            {
                throw std::runtime_error("Failed to read schema version");
            }

            version = sqlite3_column_int(statement.get(), 0);
        }

        if (version < 0 || version > 1)
        {
            throw std::runtime_error("Unsupported database schema version");
        }

        if (version == 0)
        {
            const auto path = migrations_path / "001_authentication.sql";

            std::ifstream file(path);

            if (!file)
            {
                throw std::runtime_error("Failed to open migration: " + path.string());
            }

            const std::string sql((std::istreambuf_iterator<char>(file)),
                                  std::istreambuf_iterator<char>());

            if (file.bad() || sql.empty())
            {
                throw std::runtime_error("Failed to read migration");
            }

            execute(database_.get(), sql.c_str());
            execute(database_.get(), "PRAGMA user_version = 1;");
        }

        execute(database_.get(), "COMMIT;");
    }
    catch (...)
    {
        sqlite3_exec(database_.get(), "ROLLBACK;", nullptr, nullptr, nullptr);

        throw;
    }
}

void credential_repository::create_device(std::string_view id, std::string_view name)
{
    validate_identity(id, name);

    std::scoped_lock lock(mutex_);

    auto statement = prepare(database_.get(), "INSERT INTO devices (id, name) VALUES (?, ?);");

    bind_text(statement.get(), 1, id);
    bind_text(statement.get(), 2, name);

    step(statement.get());
}

void credential_repository::create_viewer(std::string_view id, std::string_view name)
{
    validate_identity(id, name);

    std::scoped_lock lock(mutex_);

    auto statement = prepare(database_.get(), "INSERT INTO viewers (id, name) VALUES (?, ?);");

    bind_text(statement.get(), 1, id);
    bind_text(statement.get(), 2, name);

    step(statement.get());
}

std::string credential_repository::issue_credential(principal_type type, std::string_view id)
{
    const char *sql = nullptr;

    switch (type)
    {
        case principal_type::device:
            sql = "INSERT INTO credentials (token_hash, device_id) "
                  "VALUES (?, ?);";
            break;

        case principal_type::viewer:
            sql = "INSERT INTO credentials (token_hash, viewer_id) "
                  "VALUES (?, ?);";
            break;

        default:
            throw std::invalid_argument("Invalid principal type");
    }

    auto token      = generate_token();
    const auto hash = hash_token(token);

    std::scoped_lock lock(mutex_);

    auto statement = prepare(database_.get(), sql);

    bind_hash(statement.get(), 1, hash);
    bind_text(statement.get(), 2, id);

    step(statement.get());

    return token;
}

std::optional<principal> credential_repository::authenticate(std::string_view token) const
{
    if (!is_valid_token(token))
    {
        return std::nullopt;
    }

    const auto hash = hash_token(token);

    std::scoped_lock lock(mutex_);

    auto statement = prepare(database_.get(),
                             R"sql(
            SELECT
                CASE WHEN c.device_id IS NOT NULL THEN 0 ELSE 1 END,
                COALESCE(d.id, v.id),
                COALESCE(d.name, v.name)
            FROM credentials c
            LEFT JOIN devices d ON d.id = c.device_id
            LEFT JOIN viewers v ON v.id = c.viewer_id
            WHERE c.token_hash = ?
              AND c.revoked_at IS NULL;
        )sql");

    bind_hash(statement.get(), 1, hash);

    if (!step(statement.get()))
    {
        return std::nullopt;
    }

    return principal{.type = sqlite3_column_int(statement.get(), 0) == 0 ? principal_type::device
                                                                         : principal_type::viewer,
                     .id   = column_text(statement.get(), 1),
                     .name = column_text(statement.get(), 2),
                     .token_hash = hash};
}

bool credential_repository::is_credential_active(const credential_hash &token_hash) const
{
    std::scoped_lock lock(mutex_);

    auto statement = prepare(database_.get(), "SELECT 1 FROM credentials "
                                              "WHERE token_hash = ? AND revoked_at IS NULL;");

    bind_hash(statement.get(), 1, token_hash);

    return step(statement.get());
}

bool credential_repository::revoke_credential(const credential_hash &token_hash)
{
    std::scoped_lock lock(mutex_);

    auto statement = prepare(database_.get(), "UPDATE credentials SET revoked_at = unixepoch() "
                                              "WHERE token_hash = ? AND revoked_at IS NULL;");

    bind_hash(statement.get(), 1, token_hash);

    step(statement.get());

    return sqlite3_changes(database_.get()) == 1;
}

void credential_repository::grant_access(std::string_view viewer_id, std::string_view device_id)
{
    std::scoped_lock lock(mutex_);

    auto statement =
        prepare(database_.get(), "INSERT INTO device_permissions (viewer_id, device_id) "
                                 "VALUES (?, ?) "
                                 "ON CONFLICT (viewer_id, device_id) DO NOTHING;");

    bind_text(statement.get(), 1, viewer_id);
    bind_text(statement.get(), 2, device_id);

    step(statement.get());
}

void credential_repository::revoke_access(std::string_view viewer_id, std::string_view device_id)
{
    std::scoped_lock lock(mutex_);

    auto statement = prepare(database_.get(), "DELETE FROM device_permissions "
                                              "WHERE viewer_id = ? AND device_id = ?;");

    bind_text(statement.get(), 1, viewer_id);
    bind_text(statement.get(), 2, device_id);

    step(statement.get());
}

bool credential_repository::has_access(std::string_view viewer_id, std::string_view device_id) const
{
    std::scoped_lock lock(mutex_);

    auto statement = prepare(database_.get(), "SELECT 1 FROM device_permissions "
                                              "WHERE viewer_id = ? AND device_id = ?;");

    bind_text(statement.get(), 1, viewer_id);
    bind_text(statement.get(), 2, device_id);

    return step(statement.get());
}
} // namespace hush::auth
