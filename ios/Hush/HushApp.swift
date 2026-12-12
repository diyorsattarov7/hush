import SwiftUI

@main
@MainActor
struct HushApp: App {
    @State private var cameras = CamerasModel(
        signaling: SignalingClient()
    )

    var body: some Scene {
        WindowGroup {
            ContentView(model: cameras)
        }
    }
}
