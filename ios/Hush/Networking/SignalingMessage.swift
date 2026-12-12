import Foundation

enum OutgoingMessage: Encodable, Sendable {
    case registerViewer(token: String)
    case pong(nonce: String)
    case listDevices
    case startStream(deviceID: String)
    case stopStream(streamID: String)
    case subscriberAnswer(streamID: String, sdp: String)

    private enum CodingKeys: String, CodingKey {
        case type
        case token
        case nonce
        case deviceID = "device_id"
        case streamID = "stream_id"
        case sdp
    }

    func encode(to encoder: Encoder) throws {
        var container = encoder.container(keyedBy: CodingKeys.self)

        switch self {
        case .registerViewer(let token):
            try container.encode("register_viewer", forKey: .type)
            try container.encode(token, forKey: .token)

        case .pong(let nonce):
            try container.encode("pong", forKey: .type)
            try container.encode(nonce, forKey: .nonce)

        case .listDevices:
            try container.encode("list_devices", forKey: .type)

        case .startStream(let deviceID):
            try container.encode("start_stream", forKey: .type)
            try container.encode(deviceID, forKey: .deviceID)

        case .stopStream(let streamID):
            try container.encode("stop_stream", forKey: .type)
            try container.encode(streamID, forKey: .streamID)

        case .subscriberAnswer(let streamID, let sdp):
            try container.encode("subscriber_answer", forKey: .type)
            try container.encode(streamID, forKey: .streamID)
            try container.encode(sdp, forKey: .sdp)
        }
    }
}

enum IncomingMessage: Decodable, Sendable {
    case connected
    case viewerRegistered
    case ping(nonce: String)
    case deviceList([Device])
    case streamCreated(streamID: String, deviceID: String)
    case subscriberOffer(streamID: String, sdp: String)
    case streamRecovering(streamID: String, reason: String)
    case streamStopped(streamID: String, reason: String)
    case error(code: String, message: String)
    case unknown(String)

    private enum CodingKeys: String, CodingKey {
        case type
        case nonce
        case devices
        case streamID = "stream_id"
        case deviceID = "device_id"
        case sdp
        case reason
        case code
        case message
    }

    init(from decoder: Decoder) throws {
        let container = try decoder.container(keyedBy: CodingKeys.self)
        let type = try container.decode(String.self, forKey: .type)

        switch type {
        case "connected":
            self = .connected

        case "viewer_registered":
            self = .viewerRegistered

        case "ping":
            self = .ping(
                nonce: try container.decode(String.self, forKey: .nonce)
            )

        case "device_list":
            self = .deviceList(
                try container.decode([Device].self, forKey: .devices)
            )

        case "stream_created":
            self = .streamCreated(
                streamID: try container.decode(String.self, forKey: .streamID),
                deviceID: try container.decode(String.self, forKey: .deviceID)
            )

        case "subscriber_offer":
            self = .subscriberOffer(
                streamID: try container.decode(String.self, forKey: .streamID),
                sdp: try container.decode(String.self, forKey: .sdp)
            )

        case "stream_recovering":
            self = .streamRecovering(
                streamID: try container.decode(String.self, forKey: .streamID),
                reason: try container.decode(String.self, forKey: .reason)
            )

        case "stream_stopped":
            self = .streamStopped(
                streamID: try container.decode(String.self, forKey: .streamID),
                reason: try container.decode(String.self, forKey: .reason)
            )

        case "error":
            self = .error(
                code: try container.decode(String.self, forKey: .code),
                message: try container.decode(String.self, forKey: .message)
            )

        default:
            self = .unknown(type)
        }
    }
}
