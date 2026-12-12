import Foundation

enum ConnectionState: Equatable, Sendable {
    case disconnected
    case connecting
    case authenticating
    case connected
    case reconnecting(attempt: Int)
    case failed(String)

    var isConnected: Bool {
        self == .connected
    }
}
