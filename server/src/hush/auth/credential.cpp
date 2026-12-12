#include <hush/auth/credential.hpp>

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <stdexcept>

namespace hush::auth
{
std::string generate_token()
{
    std::array<unsigned char, credential_size> bytes{};

    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1)
    {
        throw std::runtime_error("Failed to generate credential");
    }

    constexpr std::string_view hex = "0123456789abcdef";

    std::string token(token_size, '\0');

    for (std::size_t i = 0; i < bytes.size(); ++i)
    {
        token[i * 2]     = hex[bytes[i] >> 4];
        token[i * 2 + 1] = hex[bytes[i] & 0x0f];
    }

    return token;
}

bool is_valid_token(std::string_view token) noexcept
{
    if (token.size() != token_size)
    {
        return false;
    }

    for (const char c : token)
    {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
        {
            return false;
        }
    }

    return true;
}

credential_hash hash_token(std::string_view token)
{
    if (!is_valid_token(token))
    {
        throw std::invalid_argument("Invalid credential format");
    }

    credential_hash hash{};
    unsigned int hash_size = 0;

    if (EVP_Digest(token.data(), token.size(), hash.data(), &hash_size, EVP_sha256(), nullptr) !=
            1 ||
        hash_size != hash.size())
    {
        throw std::runtime_error("Failed to hash credential");
    }

    return hash;
}
} // namespace hush::auth
