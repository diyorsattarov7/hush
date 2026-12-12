import Foundation
import Observation
import WebRTC

@MainActor
@Observable
final class LiveVideoModel {
    enum State: Equatable {
        case idle
        case starting
        case negotiating
        case connected
        case recovering
        case failed(String)
    }

    private(set) var state: State = .idle
    private(set) var videoTrack: RTCVideoTrack?

    @ObservationIgnored
    private let signaling: SignalingClient

    @ObservationIgnored
    private let receiver: WebRTCReceiver

    @ObservationIgnored
    private var deviceID: String?

    @ObservationIgnored
    private var streamID: String?

    @ObservationIgnored
    private var pendingDeviceID: String?

    @ObservationIgnored
    private var negotiationTask: Task<Void, Never>?

    @ObservationIgnored
    private var generation = UUID()

    init(signaling: SignalingClient) {
        self.signaling = signaling
        self.receiver = WebRTCReceiver()

        receiver.onVideoTrackChanged = { [weak self] track in
            self?.videoTrack = track
        }

        receiver.onConnectionStateChanged = { [weak self] state in
            self?.handlePeerState(state)
        }
    }

    func start(device: Device) async {
        guard deviceID == nil, pendingDeviceID == nil else {
            return
        }

        guard signaling.state.isConnected else {
            state = .failed("Not connected to server.")
            return
        }

        generation = UUID()
        let id = generation

        deviceID = device.id
        pendingDeviceID = device.id
        state = .starting

        do {
            try await signaling.send(.startStream(deviceID: device.id))
        } catch {
            guard generation == id else { return }

            reset()
            state = .failed(error.localizedDescription)
        }
    }

    func stop() {
        let previousStreamID = streamID

        reset(clearPending: false)

        if let previousStreamID {
            requestStop(previousStreamID)
        }
    }

    func handleState(_ connectionState: ConnectionState) {
        guard !connectionState.isConnected else { return }

        reset()
    }

    func handleMessage(_ message: IncomingMessage) {
        switch message {
        case .streamCreated(let newStreamID, let newDeviceID):
            if pendingDeviceID == newDeviceID {
                pendingDeviceID = nil
            }

            guard deviceID == newDeviceID else {
                requestStop(newStreamID)
                return
            }

            invalidateNegotiation()
            streamID = newStreamID
            state = .negotiating

        case .subscriberOffer(let incomingStreamID, let sdp):
            guard streamID == incomingStreamID,
                  deviceID != nil else {
                return
            }

            negotiate(streamID: incomingStreamID, sdp: sdp)

        case .streamRecovering(let incomingStreamID, _):
            guard streamID == incomingStreamID else {
                return
            }

            invalidateNegotiation()
            state = .recovering

        case .streamStopped(let incomingStreamID, let reason):
            guard streamID == incomingStreamID else {
                return
            }

            reset()
            state = .failed(reason)

        case .error(_, let message):
            if pendingDeviceID != nil {
                pendingDeviceID = nil

                if deviceID != nil {
                    reset()
                    state = .failed(message)
                }
            }

        default:
            break
        }
    }

    private func negotiate(streamID: String, sdp: String) {
        invalidateNegotiation()

        let id = generation
        state = .negotiating

        negotiationTask = Task { [weak self] in
            guard let self else { return }

            do {
                let answer = try await receiver.acceptOffer(sdp)

                try Task.checkCancellation()

                guard generation == id,
                      self.streamID == streamID else {
                    return
                }

                try await signaling.send(
                    .subscriberAnswer(
                        streamID: streamID,
                        sdp: answer
                    )
                )
            } catch {
                guard generation == id,
                      !Task.isCancelled else {
                    return
                }

                reset()
                state = .failed(error.localizedDescription)
                requestStop(streamID)
            }
        }
    }

    private func handlePeerState(_ peerState: RTCPeerConnectionState) {
        guard deviceID != nil, streamID != nil else {
            return
        }

        switch peerState {
        case .connected:
            state = .connected

        case .disconnected:
            state = .recovering

        case .failed, .closed:
            state = .recovering

        default:
            break
        }
    }

    private func invalidateNegotiation() {
        generation = UUID()

        negotiationTask?.cancel()
        negotiationTask = nil

        receiver.close()
        videoTrack = nil
    }

    private func reset(clearPending: Bool = true) {
        invalidateNegotiation()

        deviceID = nil
        streamID = nil

        if clearPending {
            pendingDeviceID = nil
        }

        state = .idle
    }

    private func requestStop(_ id: String) {
        Task { [signaling] in
            guard signaling.state.isConnected else {
                return
            }

            try? await signaling.send(.stopStream(streamID: id))
        }
    }
}
