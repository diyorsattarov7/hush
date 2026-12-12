import Foundation
import WebRTC

@MainActor
final class WebRTCReceiver: NSObject {
    enum ReceiverError: LocalizedError {
        case peerCreationFailed
        case missingAnswer
        case iceGatheringTimeout
        case missingLocalDescription

        var errorDescription: String? {
            switch self {
            case .peerCreationFailed:
                return "Could not create peer connection."
            case .missingAnswer:
                return "WebRTC did not generate an SDP answer."
            case .iceGatheringTimeout:
                return "ICE gathering timed out."
            case .missingLocalDescription:
                return "Missing local SDP description."
            }
        }
    }

    private let factory: RTCPeerConnectionFactory
    private var peer: RTCPeerConnection?
    private var generation = UUID()

    private(set) var videoTrack: RTCVideoTrack?

    var onVideoTrackChanged: ((RTCVideoTrack?) -> Void)?
    var onConnectionStateChanged: ((RTCPeerConnectionState) -> Void)?

    override init() {
        RTCInitializeSSL()
        factory = RTCPeerConnectionFactory()
        super.init()
    }

    func acceptOffer(_ sdp: String) async throws -> String {
        close()

        let currentGeneration = generation

        let configuration = RTCConfiguration()
        configuration.sdpSemantics = .unifiedPlan
        configuration.iceServers = []
        configuration.continualGatheringPolicy = .gatherOnce

        let constraints = RTCMediaConstraints(
            mandatoryConstraints: nil,
            optionalConstraints: nil
        )

        guard let connection = factory.peerConnection(
            with: configuration,
            constraints: constraints,
            delegate: self
        ) else {
            throw ReceiverError.peerCreationFailed
        }

        peer = connection

        do {
            let offer = RTCSessionDescription(
                type: .offer,
                sdp: sdp
            )

            try await applyRemoteDescription(offer, to: connection)
            try validate(currentGeneration)

            let answer = try await createAnswer(
                for: connection,
                constraints: constraints
            )

            try validate(currentGeneration)

            try await applyLocalDescription(answer, to: connection)
            try validate(currentGeneration)

            try await waitForIceGathering(
                connection,
                generation: currentGeneration
            )

            guard let description = connection.localDescription else {
                throw ReceiverError.missingLocalDescription
            }

            return description.sdp
        } catch {
            if generation == currentGeneration {
                close()
            }

            throw error
        }
    }

    func close() {
        generation = UUID()

        let connection = peer
        peer = nil

        videoTrack = nil
        onVideoTrackChanged?(nil)

        connection?.delegate = nil
        connection?.close()
    }

    private func validate(_ expectedGeneration: UUID) throws {
        try Task.checkCancellation()

        guard generation == expectedGeneration else {
            throw CancellationError()
        }
    }

    private func applyRemoteDescription(
        _ description: RTCSessionDescription,
        to connection: RTCPeerConnection
    ) async throws {
        try await withCheckedThrowingContinuation {
            (continuation: CheckedContinuation<Void, Error>) in

            connection.setRemoteDescription(description) { error in
                if let error {
                    continuation.resume(throwing: error)
                } else {
                    continuation.resume()
                }
            }
        }
    }

    private func applyLocalDescription(
        _ description: RTCSessionDescription,
        to connection: RTCPeerConnection
    ) async throws {
        try await withCheckedThrowingContinuation {
            (continuation: CheckedContinuation<Void, Error>) in

            connection.setLocalDescription(description) { error in
                if let error {
                    continuation.resume(throwing: error)
                } else {
                    continuation.resume()
                }
            }
        }
    }

    private func createAnswer(
        for connection: RTCPeerConnection,
        constraints: RTCMediaConstraints
    ) async throws -> RTCSessionDescription {
        try await withCheckedThrowingContinuation { continuation in
            connection.answer(for: constraints) { description, error in
                if let error {
                    continuation.resume(throwing: error)
                } else if let description {
                    continuation.resume(returning: description)
                } else {
                    continuation.resume(
                        throwing: ReceiverError.missingAnswer
                    )
                }
            }
        }
    }

    private func waitForIceGathering(
        _ connection: RTCPeerConnection,
        generation expectedGeneration: UUID
    ) async throws {
        let clock = ContinuousClock()
        let deadline = clock.now.advanced(by: .seconds(10))

        while true {
            try validate(expectedGeneration)

            if connection.iceGatheringState == .complete {
                return
            }

            guard clock.now < deadline else {
                throw ReceiverError.iceGatheringTimeout
            }

            try await Task.sleep(for: .milliseconds(50))
        }
    }
}

extension WebRTCReceiver: RTCPeerConnectionDelegate {
    nonisolated func peerConnection(
        _ peerConnection: RTCPeerConnection,
        didChange stateChanged: RTCSignalingState
    ) {}

    nonisolated func peerConnection(
        _ peerConnection: RTCPeerConnection,
        didAdd stream: RTCMediaStream
    ) {}

    nonisolated func peerConnection(
        _ peerConnection: RTCPeerConnection,
        didRemove stream: RTCMediaStream
    ) {}

    nonisolated func peerConnectionShouldNegotiate(
        _ peerConnection: RTCPeerConnection
    ) {}

    nonisolated func peerConnection(
        _ peerConnection: RTCPeerConnection,
        didChange newState: RTCIceConnectionState
    ) {}

    nonisolated func peerConnection(
        _ peerConnection: RTCPeerConnection,
        didChange newState: RTCIceGatheringState
    ) {}

    nonisolated func peerConnection(
        _ peerConnection: RTCPeerConnection,
        didGenerate candidate: RTCIceCandidate
    ) {}

    nonisolated func peerConnection(
        _ peerConnection: RTCPeerConnection,
        didRemove candidates: [RTCIceCandidate]
    ) {}

    nonisolated func peerConnection(
        _ peerConnection: RTCPeerConnection,
        didOpen dataChannel: RTCDataChannel
    ) {}

    nonisolated func peerConnection(
        _ peerConnection: RTCPeerConnection,
        didChange newState: RTCPeerConnectionState
    ) {
        Task { @MainActor [weak self] in
            guard let self, self.peer === peerConnection else {
                return
            }

            self.onConnectionStateChanged?(newState)
        }
    }

    nonisolated func peerConnection(
        _ peerConnection: RTCPeerConnection,
        didAdd rtpReceiver: RTCRtpReceiver,
        streams mediaStreams: [RTCMediaStream]
    ) {
        guard let track = rtpReceiver.track as? RTCVideoTrack else {
            return
        }

        Task { @MainActor [weak self] in
            guard let self, self.peer === peerConnection else {
                return
            }

            self.videoTrack = track
            self.onVideoTrackChanged?(track)
        }
    }
}
