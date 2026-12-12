import SwiftUI

struct ConnectionView: View {
    let model: CamerasModel

    @State private var server = "ws://192.168.4.37:8082/api/ws"
    @State private var token = ""

    var body: some View {
        Form {
            Section("Server") {
                TextField("WebSocket URL", text: $server)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                    .keyboardType(.URL)

                SecureField("Viewer token", text: $token)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()

                Button("Connect") {
                    model.connect(server: server, token: token)
                    token = ""
                }
                .disabled(token.isEmpty)

                Button("Disconnect", role: .destructive) {
                    model.disconnect()
                }
            }

            Section("Connection") {
                LabeledContent("Status", value: statusText)

                if let error = model.errorMessage {
                    Text(error)
                        .foregroundStyle(.red)
                }
            }
        }
    }

    private var statusText: String {
        switch model.connectionState {
        case .disconnected:
            return "Disconnected"
        case .connecting:
            return "Connecting"
        case .authenticating:
            return "Authenticating"
        case .connected:
            return "Connected"
        case .reconnecting(let attempt):
            return "Reconnecting (\(attempt))"
        case .failed(let reason):
            return reason
        }
    }
}
