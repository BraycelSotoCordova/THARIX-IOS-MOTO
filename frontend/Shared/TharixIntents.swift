import AppIntents
import Foundation

private enum MotoAction {
    case toggle, ignite, start, cut
    @MainActor func run() async throws {
        #if THARIX_APP
        let session = CockpitViewModel.shared
        switch self {
        case .toggle: try await session.contact()
        case .ignite: try await session.contact(.on)
        case .cut: try await session.contact(.off)
        case .start: try await session.timedStart()
        }
        #else
        // LiveActivityIntent is dispatched to the containing app by iOS.
        throw NSError(domain: "Tharix", code: 1, userInfo: [NSLocalizedDescriptionKey: "Abre Tharix para conectar la moto."])
        #endif
    }
}

struct ToggleContactIntent: LiveActivityIntent {
    static var title: LocalizedStringResource = "Encender/Apagar Contacto"
    func perform() async throws -> some IntentResult {
        try await MotoAction.toggle.run()
        return .result()
    }
}

struct IgniteContactIntent: LiveActivityIntent {
    static var title: LocalizedStringResource = "Encender contacto"
    func perform() async throws -> some IntentResult {
        try await MotoAction.ignite.run()
        return .result()
    }
}

struct StartEngineTimedIntent: LiveActivityIntent {
    static var title: LocalizedStringResource = "Arrancar Moto"
    static var description = IntentDescription("Acciona el arranque durante 1,3 segundos con la moto vinculada.")
    func perform() async throws -> some IntentResult {
        try await MotoAction.start.run()
        return .result()
    }
}

struct CutIgnitionIntent: LiveActivityIntent {
    static var title: LocalizedStringResource = "Apagar contacto"
    func perform() async throws -> some IntentResult {
        try await MotoAction.cut.run()
        return .result()
    }
}

#if THARIX_APP
struct TharixShortcuts: AppShortcutsProvider {
    static var appShortcuts: [AppShortcut] {
        AppShortcut(intent: ToggleContactIntent(), phrases: ["Alterna el contacto en \(.applicationName)"], shortTitle: "Alternar contacto", systemImageName: "power")
        AppShortcut(intent: IgniteContactIntent(), phrases: ["Enciende mi moto en \(.applicationName)"], shortTitle: "Encender contacto", systemImageName: "bolt.fill")
        AppShortcut(intent: StartEngineTimedIntent(), phrases: ["Arranca mi moto en \(.applicationName)"], shortTitle: "Arrancar moto", systemImageName: "engine.combustion")
        AppShortcut(intent: CutIgnitionIntent(), phrases: ["Apaga mi moto en \(.applicationName)"], shortTitle: "Apagar moto", systemImageName: "power")
    }
}
#endif
