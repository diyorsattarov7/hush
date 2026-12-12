import Foundation

struct ServerConfiguration: Codable, Equatable, Sendable {
    let url: URL

    static let developmentURL = "ws://192.168.4.37:8082/api/ws"

    init(address: String) throws {
        guard let components = URLComponents(
            string: address.trimmingCharacters(in: .whitespacesAndNewlines)
        ),
              let scheme = components.scheme,
              ["ws", "wss"].contains(scheme),
              let host = components.host,
              !host.isEmpty,
              components.user == nil,
              components.password == nil,
              components.fragment == nil,
              components.query == nil,
              components.path == "/api/ws",
              let url = components.url
        else {
            throw ConfigurationError.invalidAddress
        }

        self.url = url
    }

    enum ConfigurationError: LocalizedError {
        case invalidAddress

        var errorDescription: String? {
            "Enter a valid WebSocket server URL ending in /api/ws."
        }
    }
}
