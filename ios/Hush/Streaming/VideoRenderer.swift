import SwiftUI
import WebRTC

struct VideoRenderer: UIViewRepresentable {
    let track: RTCVideoTrack?

    final class Coordinator {
        private var track: RTCVideoTrack?

        func attach(
            _ newTrack: RTCVideoTrack?,
            to renderer: RTCMTLVideoView
        ) {
            guard track !== newTrack else {
                return
            }

            detach(from: renderer)

            track = newTrack
            track?.add(renderer)
        }

        func detach(from renderer: RTCMTLVideoView) {
            track?.remove(renderer)
            track = nil
        }
    }

    func makeCoordinator() -> Coordinator {
        Coordinator()
    }

    func makeUIView(context: Context) -> RTCMTLVideoView {
        let renderer = RTCMTLVideoView(frame: .zero)

        renderer.videoContentMode = .scaleAspectFit
        renderer.backgroundColor = .black

        context.coordinator.attach(track, to: renderer)

        return renderer
    }

    func updateUIView(
        _ renderer: RTCMTLVideoView,
        context: Context
    ) {
        context.coordinator.attach(track, to: renderer)
    }

    static func dismantleUIView(
        _ renderer: RTCMTLVideoView,
        coordinator: Coordinator
    ) {
        coordinator.detach(from: renderer)
    }
}
