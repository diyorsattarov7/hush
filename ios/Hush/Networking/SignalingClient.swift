import Foundation
import OSLog

@MainActor
final class SignalingClient {
    private enum ClientError: LocalizedError {
        case disconnected
        case invalidToken
        case invalidHeartbeat
        case unexpectedRegistration

        var errorDescription: String? {
            switch self {
            case .disconnected:
                return "Signaling is disconnected."
            case .invalidToken:
                return "Enter a valid 64-character viewer token."
            case .invalidHeartbeat:
                return "Invalid heartbeat received."
            case .unexpectedRegistration:
                return "Unexpected registration response."
            }
        }
    }

    private let logger = Logger(
        subsystem: "com.hush.local.ios",
        category: "Signaling"
    )

    private let encoder = JSONEncoder()
    private let decoder = JSONDecoder()
    private let clock = ContinuousClock()

    private var socket: URLSessionWebSocketTask?
    private var connectionTask: Task<Void, Never>?
    private var watchdogTask: Task<Void, Never>?
    private var generation = UUID()
    private var lastHeartbeat: ContinuousClock.Instant?

    private(set) var state: ConnectionState = .disconnected

    var onStateChanged: ((ConnectionState) -> Void)?
    var onMessage: ((IncomingMessage) -> Void)?

    func connect(
        to url: URL,
        token: String,
        previouslyAuthenticated: Bool = false
    ) {
        disconnect()

        guard token.utf8.count == 64,
              token.utf8.allSatisfy({
                  (48...57).contains($0) || (97...102).contains($0)
              })
        else {
            updateState(.failed(ClientError.invalidToken.localizedDescription))
            return
        }

        let id = generation
        updateState(.connecting)

        connectionTask = Task { [weak self] in
            await self?.runConnection(
                url: url,
                token: token,
                generation: id,
                previouslyAuthenticated: previouslyAuthenticated
            )
        }
    }

    func disconnect() {
        generation = UUID()

        connectionTask?.cancel()
        connectionTask = nil

        closeSocket()
        updateState(.disconnected)
    }

    func send(_ message: OutgoingMessage) async throws {
        guard state.isConnected, let socket else {
            throw ClientError.disconnected
        }

        try await transmit(message, through: socket)
    }

    private func runConnection(
        url: URL,
        token: String,
        generation id: UUID,
        previouslyAuthenticated: Bool
    ) async {
        var attempt = 0
        var hasAuthenticated = previouslyAuthenticated

        while isCurrent(id) {
            let connection = URLSession.shared.webSocketTask(with: url)
            connection.maximumMessageSize = 256 * 1024
            socket = connection
            lastHeartbeat = clock.now

            updateState(.connecting)
            connection.resume()
            startWatchdog(for: connection, generation: id)

            var registered = false

            do {
                updateState(.authenticating)

                try await transmit(
                    .registerViewer(token: token),
                    through: connection
                )

                while isCurrent(id) {
                    let frame = try await connection.receive()

                    guard isCurrent(id), socket === connection else {
                        return
                    }

                    let data: Data

                    switch frame {
                    case .string(let text):
                        data = Data(text.utf8)
                    case .data(let bytes):
                        data = bytes
                    @unknown default:
                        continue
                    }

                    let message = try decoder.decode(
                        IncomingMessage.self,
                        from: data
                    )

                    switch message {
                    case .ping(let nonce):
                        guard registered, !nonce.isEmpty else {
                            throw ClientError.invalidHeartbeat
                        }

                        try await transmit(
                            .pong(nonce: nonce),
                            through: connection
                        )

                        guard isCurrent(id) else { return }

                        lastHeartbeat = clock.now
                        logger.debug("Heartbeat acknowledged")

                    case .viewerRegistered:
                        guard !registered else {
                            throw ClientError.unexpectedRegistration
                        }

                        registered = true
                        hasAuthenticated = true
                        attempt = 0
                        lastHeartbeat = clock.now
                        updateState(.connected)

                        logger.info("Viewer registered")

                    case .connected:
                        break

                    default:
                        if registered {
                            onMessage?(message)
                        }
                    }
                }
            } catch {
                guard isCurrent(id) else { return }

                logger.warning("Signaling connection ended")
                closeSocket()

                if !hasAuthenticated {
                    updateState(.failed(
                        "Connection or authentication failed. Check the server and token."
                    ))
                    return
                }

                attempt = min(attempt + 1, 1000)
                updateState(.reconnecting(attempt: attempt))

                let delay = min(30, 1 << min(attempt - 1, 5))

                do {
                    try await Task.sleep(for: .seconds(delay))
                } catch {
                    return
                }
            }
        }
    }

    private func transmit(
        _ message: OutgoingMessage,
        through connection: URLSessionWebSocketTask
    ) async throws {
        let data = try encoder.encode(message)
        let text = String(decoding: data, as: UTF8.self)

        try await connection.send(.string(text))
    }

    private func startWatchdog(
        for connection: URLSessionWebSocketTask,
        generation id: UUID
    ) {
        watchdogTask?.cancel()

        watchdogTask = Task { [weak self, weak connection] in
            while !Task.isCancelled {
                do {
                    try await Task.sleep(for: .seconds(1))
                } catch {
                    return
                }

                guard let self, let connection,
                      self.isCurrent(id),
                      self.socket === connection,
                      let lastHeartbeat = self.lastHeartbeat
                else {
                    return
                }

                let limit: Duration = self.state.isConnected
                    ? .seconds(30)
                    : .seconds(10)

                if lastHeartbeat.duration(to: self.clock.now) >= limit {
                    self.logger.warning("Signaling watchdog timed out")
                    connection.cancel(with: .goingAway, reason: nil)
                    return
                }
            }
        }
    }

    private func closeSocket() {
        watchdogTask?.cancel()
        watchdogTask = nil

        socket?.cancel(with: .goingAway, reason: nil)
        socket = nil
        lastHeartbeat = nil
    }

    private func isCurrent(_ id: UUID) -> Bool {
        generation == id && !Task.isCancelled
    }

    private func updateState(_ newState: ConnectionState) {
        guard state != newState else { return }

        state = newState
        onStateChanged?(newState)
    }
}
