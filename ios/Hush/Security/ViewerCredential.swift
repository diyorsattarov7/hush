import Foundation

struct ViewerCredential: Codable, Equatable, Sendable {
    let server: ServerConfiguration
    let token: String

    init(server: ServerConfiguration, token: String) throws {
        let value = token.trimmingCharacters(in: .whitespacesAndNewlines)

        guard Self.isValidToken(value) else {
            throw CredentialError.invalidToken
        }

        self.server = server
        self.token = value
    }

    static func isValidToken(_ token: String) -> Bool {
        token.utf8.count == 64 &&
        token.utf8.allSatisfy {
            (48...57).contains($0) || (97...102).contains($0)
        }
    }

    enum CredentialError: LocalizedError {
        case invalidToken

        var errorDescription: String? {
            "Enter a valid 64-character viewer token."
        }
    }
}
