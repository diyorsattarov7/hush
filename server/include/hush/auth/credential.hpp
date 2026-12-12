#ifndef HUSH_AUTH_CREDENTIAL_HPP
#define HUSH_AUTH_CREDENTIAL_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace hush::auth
{
inline constexpr std::size_t credential_size = 32;
inline constexpr std::size_t token_size      = credential_size * 2;

using credential_hash = std::array<std::uint8_t, credential_size>;

[[nodiscard]] std::string generate_token();

[[nodiscard]] bool is_valid_token(std::string_view token) noexcept;

[[nodiscard]] credential_hash hash_token(std::string_view token);
} // namespace hush::auth

#endif // HUSH_AUTH_CREDENTIAL_HPP
