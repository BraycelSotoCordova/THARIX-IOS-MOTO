import SwiftUI

private struct SettingsViewModel: DynamicProperty {
    @AppStorage("auto_reconnect", store: UserDefaults(suiteName: AppPreferences.group)) var auto = true
    @AppStorage("vibrate_on_start", store: UserDefaults(suiteName: AppPreferences.group)) var vibrate = true
    @AppStorage("live_activity", store: UserDefaults(suiteName: AppPreferences.group)) var live = true
}

struct SettingsView: View {
    @ObservedObject var model: CockpitViewModel
    @Environment(\.dismiss) private var dismiss
    private var preferences = SettingsViewModel()
    @State private var confirm = false
    @State private var guide = false

    init(model: CockpitViewModel) {
        self.model = model
    }

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 16) {
                HStack {
                    RoundButton(icon: "chevron.left", label: "Volver") { dismiss() }
                    Text("Configuración").font(.title2.bold())
                    Spacer(); Logo(size: 26)
                }
                label("CONEXIÓN")
                VStack(alignment: .leading, spacing: 14) {
                    Toggle("Conectar automáticamente al abrir la app", isOn: preferences.$auto)
                    Divider()
                    HStack {
                        VStack(alignment: .leading) {
                            Text("Dispositivo guardado").font(.headline)
                            Text(model.prefs.savedName ?? "Ninguno guardado").font(.caption).foregroundStyle(Ink.subtitle)
                        }
                        Spacer()
                        Button("Olvidar") { confirm = true }.foregroundStyle(Ink.danger).padding(8).surface(Ink.error, radius: 12, border: Ink.danger)
                            .disabled(model.prefs.savedID == nil && !model.cockpit)
                    }
                }.padding().surface()
                label("SEGURIDAD Y COMPORTAMIENTO")
                VStack(alignment: .leading, spacing: 14) {
                    Toggle("Vibrar al arrancar", isOn: preferences.$vibrate)
                    Divider()
                    DisclosureGroup("Botón de Acción, Tocar Atrás y Siri", isExpanded: $guide) {
                        Text("En Atajos, busca Tharix y elige una acción. Puedes asignar ese atajo en Ajustes → Botón de Acción o en Accesibilidad → Tocar → Tocar atrás. Para Siri, di «Arranca mi moto en Tharix».")
                            .font(.footnote).foregroundStyle(Ink.subtitle).padding(.top, 8)
                    }
                    Divider()
                    Toggle("Live Activity en pantalla bloqueada", isOn: preferences.$live)
                }.padding().surface()
                label("ACERCA DE")
                HStack { Text("Versión"); Spacer(); Text("3.0.0").foregroundStyle(Ink.subtitle) }.padding().surface()
                LinearGradient(colors: [.clear, Ink.primary, .clear], startPoint: .leading, endPoint: .trailing).frame(height: 1)
                Text("By THARIX 2026 — Todos los derechos reservados").font(.system(size: 10)).foregroundStyle(Ink.muted).frame(maxWidth: .infinity)
            }.padding().frame(maxWidth: 560).frame(maxWidth: .infinity)
        }.foregroundStyle(Ink.text).tint(Ink.primary).buttonStyle(PressStyle())
        .artwork("moto_configuraciones", veil: Ink.veil.opacity(0.3))
        .onChange(of: preferences.live) { _, _ in model.publishActivity() }
        .confirmationDialog("¿Olvidar la moto y cerrar la conexión?", isPresented: $confirm) {
            Button("Olvidar dispositivo", role: .destructive) { Task { await model.forget() } }
            Button("Cancelar", role: .cancel) {}
        }
    }
    private func label(_ title: String) -> some View { Text(title).font(.caption.bold()).tracking(1).foregroundStyle(Ink.lavender) }
}
