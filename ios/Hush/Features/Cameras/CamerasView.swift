import SwiftUI

struct CamerasView: View {
    let model: CamerasModel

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
                    Label(device.name, systemImage: "video")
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
            ToolbarItem(placement: .topBarLeading) {
                Button {
                    model.disconnect()
                } label: {
                    Image(systemName: "rectangle.portrait.and.arrow.right")
                }
                .accessibilityLabel("Disconnect")
            }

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
