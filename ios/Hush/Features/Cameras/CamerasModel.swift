import Foundation
import Observation

@MainActor
@Observable
final class CamerasModel {
    private(set) var connectionState: ConnectionState = .disconnected
    private(set) var devices: [Device] = []
    private(set) var errorMessage: String?

    @ObservationIgnored
    private let signaling: SignalingClient

    init(signaling: SignalingClient) {
        self.signaling = signaling

        signaling.onStateChanged = { [weak self] state in
            self?.handleState(state)
        }

        signaling.onMessage = { [weak self] message in
            self?.handleMessage(message)
        }
    }

    func connect(server: String, token: String) {
        errorMessage = nil

        guard let url = URL(string: server),
              let scheme = url.scheme,
              ["ws", "wss"].contains(scheme),
              url.host != nil
        else {
            errorMessage = "Enter a valid WebSocket URL."
            return
        }

        signaling.connect(
            to: url,
            token: token.trimmingCharacters(in: .whitespacesAndNewlines)
        )
    }

    func disconnect() {
        signaling.disconnect()
    }

    func refreshDevices() async {
        guard connectionState.isConnected else { return }

        do {
            try await signaling.send(.listDevices)
        } catch {
            errorMessage = "Unable to refresh cameras."
        }
    }

    private func handleState(_ state: ConnectionState) {
        connectionState = state

        if state.isConnected {
            errorMessage = nil

            Task { [weak self] in
                await self?.refreshDevices()
            }
        } else {
            devices = []
        }
    }

    private func handleMessage(_ message: IncomingMessage) {
        switch message {
        case .deviceList(let devices):
            self.devices = devices.filter(\.supportsVideo)

        case .error(_, let message):
            errorMessage = message

        default:
            break
        }
    }
}
