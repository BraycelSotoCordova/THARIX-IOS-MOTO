import SwiftUI

@main
@MainActor
struct TharixApp: App {
    @StateObject private var model = CockpitViewModel.shared
    @Environment(\.scenePhase) private var phase
    @State private var splash = true
    var body: some Scene {
        WindowGroup {
            ZStack {
                if model.cockpit { CockpitView(model: model) } else { PairingView(model: model, ble: model.ble) }
                if splash { TharixSplashView(reconnecting: model.cockpit).transition(.opacity) }
            }
            .preferredColorScheme(.dark).foregroundStyle(Ink.text).tint(Ink.primary).buttonStyle(PressStyle())
            .task {
                try? await Task.sleep(for: .milliseconds(420))
                withAnimation(.easeOut(duration: 0.15)) { splash = false }
            }
            .sheet(isPresented: $model.settings) { SettingsView(model: model).preferredColorScheme(.dark) }
            .alert("Tharix", isPresented: Binding(get: { model.alert != nil }, set: { if !$0 { model.alert = nil } })) {
                Button("Entendido") { model.alert = nil }
            } message: { Text(model.alert ?? "") }
            .onChange(of: phase, initial: true) { _, newPhase in model.scene(newPhase) }
        }
    }
}
