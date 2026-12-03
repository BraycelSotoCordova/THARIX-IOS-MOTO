import WidgetKit
import SwiftUI
import ActivityKit
import AppIntents

@main
struct TharixWidgets: WidgetBundle {
    var body: some Widget {
        TharixLiveActivity()
        if #available(iOSApplicationExtension 18.0, *) { TharixContactControl() }
    }
}

private struct TharixLiveActivity: Widget {
    var body: some WidgetConfiguration {
        ActivityConfiguration(for: TharixActivity.self) { context in
            VStack(alignment: .leading, spacing: 10) {
                HStack {
                    mark
                    Text(context.attributes.deviceName).font(.headline)
                    Spacer()
                    indicator(context.state)
                }
                Text(summary(context.state)).font(.subheadline)
                controls(context.state)
            }.padding().foregroundStyle(.white)
            .activityBackgroundTint(Color(red: 0.075, green: 0.067, blue: 0.133))
            .activitySystemActionForegroundColor(.white)
        } dynamicIsland: { context in
            DynamicIsland {
                DynamicIslandExpandedRegion(.leading) { HStack { mark; Text(context.attributes.deviceName).lineLimit(1) } }
                DynamicIslandExpandedRegion(.trailing) { indicator(context.state) }
                DynamicIslandExpandedRegion(.bottom) {
                    VStack { Text(summary(context.state)).font(.caption); controls(context.state) }
                }
            } compactLeading: { mark } compactTrailing: { indicator(context.state) }
              minimal: { indicator(context.state) }
        }
    }
    private var mark: some View {
        Image("tharix_logo").resizable().scaledToFit().frame(width: 24, height: 24).accessibilityLabel("Tharix")
    }
    private func indicator(_ state: TharixActivity.ContentState) -> some View {
        Image(systemName: state.starting ? "bolt.fill" : (state.connected ? "antenna.radiowaves.left.and.right" : "antenna.radiowaves.left.and.right.slash"))
            .foregroundStyle(state.starting ? Color.orange : (state.connected ? Color.green : Color.gray))
            .accessibilityLabel(state.connected ? "Conectado" : "Desconectado")
    }
    private func summary(_ state: TharixActivity.ContentState) -> String {
        if !state.connected { return "Reconectando…" }
        return state.starting ? "⚡ Arrancando motor…" : (state.contact ? "Contacto: ON" : "Contacto: OFF")
    }
    private func controls(_ state: TharixActivity.ContentState) -> some View {
        HStack {
            Button(intent: ToggleContactIntent()) { Label("Contacto", systemImage: "power") }
            Button(intent: StartEngineTimedIntent()) { Label("Arrancar 1,3 s", systemImage: "bolt.fill") }
        }.buttonStyle(.bordered).tint(.purple).disabled(!state.connected || state.starting)
    }
}

@available(iOSApplicationExtension 18.0, *)
private struct TharixContactControl: ControlWidget {
    private struct Provider: ControlValueProvider {
        var previewValue: TharixActivity.ContentState { TharixActivity.offline }
        func currentValue() async throws -> TharixActivity.ContentState { TharixActivity.snapshot }
    }
    var body: some ControlWidgetConfiguration {
        StaticControlConfiguration(kind: TharixActivity.controlKind, provider: Provider()) { state in
            ControlWidgetButton(action: ToggleContactIntent()) {
                Label(state.connected ? (state.contact ? "Contacto ON" : "Contacto OFF") : "Sin conexión", systemImage: "power")
            }
        }.displayName("Contacto Tharix").description("Alterna el contacto de la moto vinculada.")
    }
}
