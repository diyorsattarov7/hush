#include <hush/auth/credential.hpp>

#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_set>

namespace
{
void require(bool condition, const char *message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

void test_generation()
{
    std::unordered_set<std::string> tokens;

    for (std::size_t i = 0; i < 10000; ++i)
    {
        auto token = hush::auth::generate_token();

        require(token.size() == hush::auth::token_size, "Incorrect token size");

        require(hush::auth::is_valid_token(token), "Generated malformed token");

        require(tokens.insert(token).second, "Duplicate token generated");
    }
}

void test_validation()
{
    using hush::auth::is_valid_token;

    require(is_valid_token(std::string(64, 'a')), "Valid token rejected");
    require(is_valid_token(std::string(64, '0')), "Valid token rejected");

    require(!is_valid_token(""), "Empty token accepted");
    require(!is_valid_token(std::string(63, 'a')), "Short token accepted");
    require(!is_valid_token(std::string(65, 'a')), "Long token accepted");
    require(!is_valid_token(std::string(64, 'A')), "Uppercase token accepted");
    require(!is_valid_token(std::string(64, 'g')), "Invalid hex accepted");
    require(!is_valid_token(std::string(64, ' ')), "Whitespace accepted");
    require(!is_valid_token(std::string(64, '\0')), "Null bytes accepted");
}

void test_hashing()
{
    const auto first  = std::string(64, '0');
    const auto second = std::string(64, '1');

    require(hush::auth::hash_token(first) == hush::auth::hash_token(first),
            "Hash is not deterministic");

    require(hush::auth::hash_token(first) != hush::auth::hash_token(second),
            "Different tokens produced identical hashes");

    constexpr hush::auth::credential_hash expected{0x60, 0xe0, 0x5b, 0xd1, 0xb1, 0x95, 0xaf, 0x2f,
                                                   0x94, 0x11, 0x2f, 0xa7, 0x19, 0x7a, 0x5c, 0x88,
                                                   0x28, 0x90, 0x58, 0x84, 0x0c, 0xe7, 0xc6, 0xdf,
                                                   0x96, 0x93, 0x75, 0x6b, 0xc6, 0x25, 0x0f, 0x55};

    require(hush::auth::hash_token(first) == expected, "SHA-256 test vector mismatch");
}

void test_invalid_hash_input()
{
    bool rejected = false;

    try
    {
        static_cast<void>(hush::auth::hash_token("invalid"));
    }
    catch (const std::invalid_argument &)
    {
        rejected = true;
    }

    require(rejected, "Malformed token was hashed");
}
} // namespace

int main()
{
    try
    {
        test_generation();
        std::cout << "[PASS] Credential generation\n";

        test_validation();
        std::cout << "[PASS] Credential validation\n";

        test_hashing();
        std::cout << "[PASS] Credential hashing\n";

        test_invalid_hash_input();
        std::cout << "[PASS] Invalid hash input rejection\n";

        std::cout << "\nAll credential tests passed\n";

        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "[FAIL] " << error.what() << '\n';

        return 1;
    }
}
