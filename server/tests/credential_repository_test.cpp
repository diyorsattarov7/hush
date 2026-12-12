#include <hush/auth/credential_repository.hpp>

#include <iostream>
#include <stdexcept>

namespace
{
using namespace hush::auth;

void require(bool condition, const char *message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

template <typename function_type> void require_failure(function_type function, const char *message)
{
    try
    {
        function();
    }
    catch (const std::exception &)
    {
        return;
    }

    throw std::runtime_error(message);
}

void test_authentication(credential_repository &repository)
{
    repository.create_device("doorbell", "Front Door");
    repository.create_viewer("owner", "Owner");
    repository.create_viewer("guest", "Guest");

    const auto device_token = repository.issue_credential(principal_type::device, "doorbell");

    const auto viewer_token = repository.issue_credential(principal_type::viewer, "owner");

    const auto device = repository.authenticate(device_token);
    const auto viewer = repository.authenticate(viewer_token);

    require(device.has_value(), "Device authentication failed");
    require(viewer.has_value(), "Viewer authentication failed");

    require(device->type == principal_type::device, "Incorrect device type");
    require(viewer->type == principal_type::viewer, "Incorrect viewer type");

    require(device->id == "doorbell", "Incorrect device identity");
    require(viewer->id == "owner", "Incorrect viewer identity");

    require(device->name == "Front Door", "Incorrect device name");
    require(viewer->name == "Owner", "Incorrect viewer name");

    require(device->token_hash == hash_token(device_token), "Incorrect credential hash");

    require(!repository.authenticate("invalid"), "Malformed credential accepted");

    require(!repository.authenticate(generate_token()), "Unknown credential accepted");
}

void test_permissions(credential_repository &repository)
{
    require(!repository.has_access("owner", "doorbell"), "Access granted by default");

    repository.grant_access("owner", "doorbell");
    repository.grant_access("owner", "doorbell");

    require(repository.has_access("owner", "doorbell"), "Permission grant failed");

    require(!repository.has_access("guest", "doorbell"), "Permission leaked to another viewer");

    repository.revoke_access("owner", "doorbell");
    repository.revoke_access("owner", "doorbell");

    require(!repository.has_access("owner", "doorbell"), "Permission revocation failed");
}

void test_revocation(credential_repository &repository)
{
    const auto first = repository.issue_credential(principal_type::viewer, "owner");

    const auto second = repository.issue_credential(principal_type::viewer, "owner");

    const auto hash = hash_token(first);

    require(first != second, "Duplicate credentials issued");

    require(repository.is_credential_active(hash), "New credential is inactive");

    require(repository.revoke_credential(hash), "Credential revocation failed");

    require(!repository.is_credential_active(hash), "Revoked credential remains active");

    require(!repository.authenticate(first), "Revoked credential authenticated");

    require(repository.authenticate(second).has_value(), "Revocation affected another credential");

    require(!repository.revoke_credential(hash), "Repeated revocation reported a change");
}

void test_constraints(credential_repository &repository)
{
    require_failure([&] { repository.create_device("doorbell", "Duplicate"); },
                    "Duplicate device accepted");

    require_failure([&] { repository.create_viewer("", "Invalid"); }, "Empty identity accepted");

    require_failure(
        [&] { static_cast<void>(repository.issue_credential(principal_type::device, "missing")); },
        "Credential issued for nonexistent device");

    require_failure(
        [&] { static_cast<void>(repository.issue_credential(principal_type::viewer, "missing")); },
        "Credential issued for nonexistent viewer");

    require_failure([&] { repository.grant_access("missing", "doorbell"); },
                    "Permission granted to nonexistent viewer");

    require_failure([&] { repository.grant_access("owner", "missing"); },
                    "Permission granted for nonexistent device");
}

void test_parameter_binding(credential_repository &repository)
{
    constexpr std::string_view id = "viewer'; DROP TABLE devices; --";

    repository.create_viewer(id, "O'Brien");

    const auto token = repository.issue_credential(principal_type::viewer, id);

    const auto identity = repository.authenticate(token);

    require(identity.has_value(), "Special-character identity failed");
    require(identity->id == id, "Identity was altered");
    require(identity->name == "O'Brien", "Name was altered");

    repository.grant_access(id, "doorbell");

    require(repository.has_access(id, "doorbell"), "Parameterized permission query failed");
}
} // namespace

int main()
{
    try
    {
        credential_repository repository(":memory:", "server/migrations");

        test_authentication(repository);
        std::cout << "[PASS] Authentication\n";

        test_permissions(repository);
        std::cout << "[PASS] Device permissions\n";

        test_revocation(repository);
        std::cout << "[PASS] Credential revocation\n";

        test_constraints(repository);
        std::cout << "[PASS] Database constraints\n";

        test_parameter_binding(repository);
        std::cout << "[PASS] Parameter binding\n";

        std::cout << "\nAll credential repository tests passed\n";

        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "[FAIL] " << error.what() << '\n';

        return 1;
    }
}
