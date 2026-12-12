import Foundation

struct Device: Decodable, Identifiable, Equatable, Sendable {
    let id: String
    let name: String
    let type: String
    let capabilities: [String]

    var supportsVideo: Bool {
        capabilities.contains("video")
    }

    private enum CodingKeys: String, CodingKey {
        case id = "device_id"
        case name
        case type = "device_type"
        case capabilities
    }
}
