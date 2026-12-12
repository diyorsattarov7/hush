import SwiftUI

struct CamerasView: View {
    let model: CamerasModel
    let liveVideo: LiveVideoModel

    var body: some View {
        List {
            if model.devices.isEmpty {
                ContentUnavailableView(
                    "No Cameras",
                    systemImage: "video",
                    description: Text("No authorized cameras are online.")
                )
            } else {
                ForEach(model.devices) { device in
                    NavigationLink {
                        LiveVideoView(device: device, model: liveVideo)
                    } label: {
                        Label(device.name, systemImage: "video")
                    }
                }
            }

            if let error = model.errorMessage {
                Text(error)
                    .foregroundStyle(.red)
            }
        }
        .refreshable {
            await model.refreshDevices()
        }
        .toolbar {
            ToolbarItem(placement: .topBarTrailing) {
                Button {
                    Task {
                        await model.refreshDevices()
                    }
                } label: {
                    Image(systemName: "arrow.clockwise")
                }
                .accessibilityLabel("Refresh cameras")
            }
        }
    }
}
