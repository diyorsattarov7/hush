import SwiftUI

@main
@MainActor
struct HushApp: App {
    @State private var authentication: AuthenticationModel
    @State private var cameras: CamerasModel

    init() {
        let signaling = SignalingClient()

        let authentication = AuthenticationModel(
            signaling: signaling,
            keychain: KeychainStore()
        )

        let cameras = CamerasModel(signaling: signaling)

        signaling.onStateChanged = {
            [weak authentication, weak cameras] state in

            authentication?.handleState(state)
            cameras?.handleState(state)
        }

        signaling.onMessage = { [weak cameras] message in
            cameras?.handleMessage(message)
        }

        _authentication = State(initialValue: authentication)
        _cameras = State(initialValue: cameras)
    }

    var body: some Scene {
        WindowGroup {
            ContentView(
                authentication: authentication,
                cameras: cameras
            )
        }
    }
}
