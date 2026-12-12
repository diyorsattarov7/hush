import SwiftUI

struct AuthenticationView: View {
    let model: AuthenticationModel

    @State private var server = ""
    @State private var token = ""

    var body: some View {
        Form {
            if model.hasSavedCredential {
                Section("Saved connection") {
                    Text(model.serverAddress)
                        .font(.footnote)

                    Button("Reconnect") {
                        model.connectSaved()
                    }
                    .disabled(isBusy)
                }
            }

            Section("Credentials") {
                TextField("Server URL", text: $server)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                    .keyboardType(.URL)

                SecureField("Viewer token", text: $token)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()

                Button("Sign In") {
                    model.signIn(server: server, token: token)
                    token = ""
                }
                .disabled(token.isEmpty || isBusy)
            }

            Section("Connection") {
                LabeledContent("Status", value: statusText)

                if isBusy {
                    ProgressView()
                }

                if let error = model.errorMessage {
                    Text(error)
                        .foregroundStyle(.red)
                }

                Button("Disconnect", role: .destructive) {
                    model.disconnect()
                }
                .disabled(!isBusy)

                if model.hasSavedCredential {
                    Button("Sign Out", role: .destructive) {
                        model.signOut()
                    }
                }
            }
        }
        .onAppear {
            if server.isEmpty {
                server = model.serverAddress
            }
        }
    }

    private var isBusy: Bool {
        switch model.connectionState {
        case .connecting, .authenticating, .reconnecting:
            return true

        default:
            return false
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
