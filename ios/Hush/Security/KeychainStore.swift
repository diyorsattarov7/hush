import Foundation
import Security

struct KeychainStore {
    private let service = "com.hush.local.ios.credentials"
    private let account = "viewer"

    private var query: [String: Any] {
        [
            kSecClass as String: kSecClassGenericPassword,
            kSecAttrService as String: service,
            kSecAttrAccount as String: account
        ]
    }

    func load() throws -> ViewerCredential? {
        var request = query

        request[kSecReturnData as String] = true
        request[kSecMatchLimit as String] = kSecMatchLimitOne

        var result: CFTypeRef?

        let status = SecItemCopyMatching(
            request as CFDictionary,
            &result
        )

        if status == errSecItemNotFound {
            return nil
        }

        try check(status)

        guard let data = result as? Data else {
            throw KeychainError.invalidData
        }

        let stored = try JSONDecoder().decode(
            ViewerCredential.self,
            from: data
        )

        let server = try ServerConfiguration(
            address: stored.server.url.absoluteString
        )

        return try ViewerCredential(
            server: server,
            token: stored.token
        )
    }

    func save(_ credential: ViewerCredential) throws {
        let data = try JSONEncoder().encode(credential)

        let attributes: [String: Any] = [
            kSecValueData as String: data,
            kSecAttrAccessible as String:
                kSecAttrAccessibleWhenUnlockedThisDeviceOnly
        ]

        let status = SecItemUpdate(
            query as CFDictionary,
            attributes as CFDictionary
        )

        if status == errSecItemNotFound {
            let item = query.merging(attributes) { _, new in new }

            try check(SecItemAdd(item as CFDictionary, nil))
        } else {
            try check(status)
        }
    }

    func delete() throws {
        let status = SecItemDelete(query as CFDictionary)

        if status != errSecItemNotFound {
            try check(status)
        }
    }

    private func check(_ status: OSStatus) throws {
        guard status == errSecSuccess else {
            throw KeychainError.operationFailed(status)
        }
    }

    enum KeychainError: LocalizedError {
        case invalidData
        case operationFailed(OSStatus)

        var errorDescription: String? {
            switch self {
            case .invalidData:
                return "Stored credentials are invalid."

            case .operationFailed(let status):
                return "Secure storage operation failed (\(status))."
            }
        }
    }
}
