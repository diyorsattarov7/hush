import Foundation
import Observation

@MainActor
@Observable
final class AuthenticationModel {
    private(set) var connectionState: ConnectionState = .disconnected
    private(set) var hasSavedCredential = false
    private(set) var errorMessage: String?
    private(set) var serverAddress = ServerConfiguration.developmentURL

    @ObservationIgnored
    private let signaling: SignalingClient

    @ObservationIgnored
    private let keychain: KeychainStore

    @ObservationIgnored
    private var savedCredential: ViewerCredential?

    @ObservationIgnored
    private var pendingCredential: ViewerCredential?

    @ObservationIgnored
    private var restored = false

    init(signaling: SignalingClient, keychain: KeychainStore) {
        self.signaling = signaling
        self.keychain = keychain
    }

    func restore() {
        guard !restored else { return }
        restored = true

        do {
            savedCredential = try keychain.load()
            hasSavedCredential = savedCredential != nil

            if let credential = savedCredential {
                serverAddress = credential.server.url.absoluteString
                connectSaved()
            }
        } catch {
            errorMessage = "Unable to load saved credentials."
        }
    }

    func signIn(server: String, token: String) {
        errorMessage = nil

        do {
            let configuration = try ServerConfiguration(address: server)

            let credential = try ViewerCredential(
                server: configuration,
                token: token
            )

            signaling.disconnect()
            pendingCredential = credential

            signaling.connect(
                to: configuration.url,
                token: credential.token
            )
        } catch {
            errorMessage = error.localizedDescription
        }
    }

    func connectSaved() {
        guard let credential = savedCredential else { return }

        errorMessage = nil

        signaling.disconnect()
        pendingCredential = nil

        signaling.connect(
            to: credential.server.url,
            token: credential.token,
            previouslyAuthenticated: true
        )
    }

    func disconnect() {
        pendingCredential = nil
        signaling.disconnect()
    }

    func signOut() {
        disconnect()
        errorMessage = nil

        do {
            try keychain.delete()

            savedCredential = nil
            hasSavedCredential = false
        } catch {
            errorMessage = "Unable to delete saved credentials. Try again."
        }
    }

    func handleState(_ state: ConnectionState) {
        connectionState = state

        switch state {
        case .connected:
            guard let credential = pendingCredential else { return }

            pendingCredential = nil

            do {
                try keychain.save(credential)

                savedCredential = credential
                hasSavedCredential = true
                serverAddress = credential.server.url.absoluteString
            } catch {
                errorMessage = "Connected, but unable to save credentials."
            }

        case .failed, .disconnected:
            pendingCredential = nil

        default:
            break
        }
    }
}
