import SwiftUI

@main
@MainActor
struct HushApp: App {
    @State private var authentication: AuthenticationModel
    @State private var cameras: CamerasModel
    @State private var liveVideo: LiveVideoModel

    init() {
        let signaling = SignalingClient()

        let authentication = AuthenticationModel(
            signaling: signaling,
            keychain: KeychainStore()
        )

        let cameras = CamerasModel(signaling: signaling)
        let liveVideo = LiveVideoModel(signaling: signaling)

        signaling.onStateChanged = {
            [weak authentication, weak cameras, weak liveVideo] state in

            authentication?.handleState(state)
            cameras?.handleState(state)
            liveVideo?.handleState(state)
        }

        signaling.onMessage = {
            [weak cameras, weak liveVideo] message in

            cameras?.handleMessage(message)
            liveVideo?.handleMessage(message)
        }

        _authentication = State(initialValue: authentication)
        _cameras = State(initialValue: cameras)
        _liveVideo = State(initialValue: liveVideo)
    }

    var body: some Scene {
        WindowGroup {
            ContentView(
                authentication: authentication,
                cameras: cameras,
                liveVideo: liveVideo
            )
        }
    }
}
