import SwiftUI

struct ContentView: View {
    let model: CamerasModel

    var body: some View {
        NavigationStack {
            Group {
                if model.connectionState.isConnected {
                    CamerasView(model: model)
                } else {
                    ConnectionView(model: model)
                }
            }
            .navigationTitle("Hush")
        }
    }
}
