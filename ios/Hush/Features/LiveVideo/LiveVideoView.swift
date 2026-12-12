import SwiftUI

struct LiveVideoView: View {
    let device: Device
    let model: LiveVideoModel

    var body: some View {
        VStack(spacing: 16) {
            VideoRenderer(track: model.videoTrack)
                .aspectRatio(16.0 / 9.0, contentMode: .fit)
                .background(.black)
                .clipShape(RoundedRectangle(cornerRadius: 12))

            statusView

            Spacer()
        }
        .padding()
        .navigationTitle(device.name)
        .navigationBarTitleDisplayMode(.inline)
        .task {
            await model.start(device: device)
        }
        .onDisappear {
            model.stop()
        }
    }

    @ViewBuilder
    private var statusView: some View {
        switch model.state {
        case .idle:
            Text("Stream stopped")
                .foregroundStyle(.secondary)

        case .starting:
            ProgressView("Starting camera…")

        case .negotiating:
            ProgressView("Connecting video…")

        case .connected:
            Label("Connected", systemImage: "video.fill")
                .foregroundStyle(.green)

        case .recovering:
            ProgressView("Recovering stream…")

        case .failed(let message):
            VStack(spacing: 12) {
                Text(message)
                    .foregroundStyle(.red)

                Button("Try Again") {
                    Task {
                        await model.start(device: device)
                    }
                }
            }
        }
    }
}
