import SwiftUI

struct ContentView: View {
    let authentication: AuthenticationModel
    let cameras: CamerasModel
    let liveVideo: LiveVideoModel

    var body: some View {
        NavigationStack {
            Group {
                if authentication.connectionState.isConnected {
                    CamerasView(model: cameras, liveVideo: liveVideo)
                        .toolbar {
                            ToolbarItem(placement: .topBarLeading) {
                                connectionMenu
                            }
                        }
                } else {
                    AuthenticationView(model: authentication)
                }
            }
            .navigationTitle("Hush")
        }
        .task {
            authentication.restore()
        }
    }

    private var connectionMenu: some View {
        Menu {
            Button("Disconnect") {
                authentication.disconnect()
            }

            Button("Sign Out", role: .destructive) {
                authentication.signOut()
            }
        } label: {
            Image(systemName: "person.crop.circle")
        }
        .accessibilityLabel("Connection settings")
    }
}
