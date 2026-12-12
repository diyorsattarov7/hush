import Foundation
import Observation

@MainActor
@Observable
final class CamerasModel {
    private(set) var devices: [Device] = []
    private(set) var errorMessage: String?

    @ObservationIgnored
    private let signaling: SignalingClient

    @ObservationIgnored
    private var generation = UUID()

    init(signaling: SignalingClient) {
        self.signaling = signaling
    }

    func refreshDevices() async {
        guard signaling.state.isConnected else { return }

        let id = generation

        do {
            try await signaling.send(.listDevices)
        } catch {
            guard generation == id else { return }
            errorMessage = "Unable to refresh cameras."
        }
    }

    func handleState(_ state: ConnectionState) {
        generation = UUID()
        devices = []
        errorMessage = nil

        if state.isConnected {
            let id = generation

            Task { [weak self] in
                guard let self, self.generation == id else { return }
                await self.refreshDevices()
            }
        }
    }

    func handleMessage(_ message: IncomingMessage) {
        switch message {
        case .deviceList(let devices):
            self.devices = devices.filter(\.supportsVideo)
            errorMessage = nil

        case .error(_, let message):
            errorMessage = message

        default:
            break
        }
    }
}
