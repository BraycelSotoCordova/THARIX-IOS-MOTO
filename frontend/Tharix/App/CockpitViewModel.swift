import SwiftUI
import UIKit
import WidgetKit

@MainActor
final class CockpitViewModel: ObservableObject {
    static let shared = CockpitViewModel()
    enum Link { case disconnected, connecting, connected }
    let ble = BLEMotoService()
    let prefs = AppPreferences()
    private lazy var lockout = PinLockoutManager(defaults: prefs.defaults)
    private lazy var starter = StarterControl(transport: ble)
    private let haptics = HapticsManager()
    private let activities = ActivityPresenter()

    @Published private(set) var cockpit = false
    @Published private(set) var link: Link = .disconnected
    @Published private(set) var status = MotoStatus.offline
    @Published private(set) var name = "Moto Tharix"
    @Published private(set) var starting = false
    @Published private(set) var busy = false
    @Published private(set) var lockUntil = Date.distantPast
    @Published private(set) var pinFailures = 0
    @Published var message = ""
    @Published var alert: String?
    @Published var settings = false

    private var deviceID: UUID?
    private var sessionPIN: String?
    private var active = false
    private var releaseDue = false
    private var releasing = false
    private var generation = 0
    private var recovery: Task<Void, Never>?
    private var heartbeat: Task<Void, Never>?
    private var timer: Task<Void, Never>?
    private var timedResult: CheckedContinuation<Void, Error>?
    private var backgroundTime = UIBackgroundTaskIdentifier.invalid

    private init() {
        lockUntil = PinLockoutManager(defaults: prefs.defaults).until
        ble.onStatus = { [weak self] value in
            guard let self, self.link == .connected else { return }
            self.status = value
            self.publishActivity()
        }
        ble.onDrop = { [weak self] error in self?.lost(error) }
        if prefs.defaults.bool(forKey: "auto_reconnect"), lockUntil <= Date(),
           let id = prefs.savedID, let pin = KeychainStore.read() {
            deviceID = id; sessionPIN = pin; name = prefs.savedName ?? name
            cockpit = true
            reconnect()
        } else { publishActivity() }
    }

    func scene(_ phase: ScenePhase) {
        active = phase == .active
        if !active {
            finishStart()
            heartbeat?.cancel()
            return
        }
        if link == .connected {
            startHeartbeat()
            Task { await refresh() }
        } else if cockpit, recovery == nil, deviceID != nil, sessionPIN != nil, link != .connecting {
            reconnect()
        }
    }

    func pair(_ device: NearbyMoto, pin: String, remember: Bool) async {
        guard !busy, !cockpit, lockUntil <= Date(), pin.count == 6,
              pin.allSatisfy({ $0.isASCII && ($0.isLetter || $0.isNumber) }) else { return }
        busy = true
        let epoch = generation
        deviceID = device.id; name = device.name; sessionPIN = pin
        message = "Verificando PIN…"
        do {
            try await handshake(epoch, didAuthenticate: {
                if remember {
                    try KeychainStore.save(pin)
                    self.prefs.remember(device.id, name: device.name)
                } else {
                    try KeychainStore.delete()
                    self.prefs.forget()
                }
            })
            cockpit = true
            connected()
        } catch {
            guard epoch == generation else { return }
            handlePairError(error)
            ble.close()
            link = .disconnected
        }
        if epoch == generation { busy = false }
    }

    private func handshake(_ epoch: Int, didAuthenticate: () throws -> Void = {}) async throws {
        guard let id = deviceID, let pin = sessionPIN, lockUntil <= Date() else { throw MotoError.disconnected }
        link = .connecting
        try await ble.connect(id)
        try check(epoch)
        _ = try await ble.execute(.pin(pin))
        try check(epoch)
        lockout.reset()
        lockUntil = lockout.until
        try didAuthenticate()
        if releaseDue {
            _ = try await ble.execute(.releaseStarter)
            try check(epoch)
            releaseDue = false
        }
        _ = try await ble.execute(.connect)
        try check(epoch)
        guard let state = try await ble.execute(.status), state.conectado else { throw MotoError.disconnected }
        try check(epoch)
        status = state
    }
    private func check(_ epoch: Int) throws {
        guard epoch == generation, !Task.isCancelled else { throw CancellationError() }
    }
    private func connected() {
        link = .connected; message = ""
        publishActivity()
        startHeartbeat()
    }

    private func handlePairError(_ error: Error) {
        message = error.localizedDescription
        guard case MotoError.rejected(let code, _, let seconds) = error,
              ["pin_incorrecto", "bloqueado", "no_autenticado"].contains(code) else { return }
        if code != "no_autenticado" { lockout.failed(remoteSeconds: seconds) }
        if prefs.savedID == deviceID { try? KeychainStore.delete() }
        sessionPIN = nil
        lockUntil = lockout.until
        pinFailures += 1
        UINotificationFeedbackGenerator().notificationOccurred(.error)
    }

    func reconnect() {
        guard cockpit, recovery == nil, link != .connected else { return }
        let epoch = generation
        recovery = Task {
            var window = RecoveryWindow()
            defer { if epoch == generation { self.recovery = nil } }
            while !Task.isCancelled, epoch == self.generation {
                do {
                    try await self.handshake(epoch)
                    self.connected()
                    return
                } catch {
                    guard epoch == self.generation, !Task.isCancelled else { return }
                    self.ble.close()
                    if case MotoError.rejected(let code, _, _) = error {
                        self.handlePairError(error)
                        self.link = .disconnected
                        self.publishActivity()
                        if ["pin_incorrecto","bloqueado","no_autenticado"].contains(code) {
                            self.cockpit = false
                            self.alert = "🔒 Autenticación fallida. " + self.message
                        } else { self.alert = self.message }
                        return
                    }
                    if window.failed(at: Date()) {
                        self.link = .disconnected
                        self.status = .offline
                        self.publishActivity()
                        self.message = "Se perdió la señal Bluetooth."
                        self.alert = "Se perdió la señal. El ESP32 gestiona el corte automático de la ignición."
                        return
                    }
                    self.message = "⚠️ Señal Bluetooth débil — reintentando (\(window.failures))…"
                    do { try await Task.sleep(for: .seconds(2)) } catch { return }
                }
            }
        }
    }

    private func lost(_ error: Error) {
        guard link == .connected else { return }
        link = .connecting
        heartbeat?.cancel()
        finishStart()
        status = .offline
        message = error.localizedDescription
        publishActivity()
        ble.close()
        reconnect()
    }

    func refresh() async {
        guard link == .connected else { reconnect(); return }
        do { try await syncStatus(); message = "Conexión actualizada" }
        catch { lost(error) }
    }
    private func syncStatus() async throws {
        let epoch = generation
        guard let value = try await ble.execute(.status) else { throw MotoError.invalidReply }
        try check(epoch)
        status = value
        publishActivity()
    }
    private func startHeartbeat() {
        heartbeat?.cancel()
        guard active else { return }
        heartbeat = Task {
            while !Task.isCancelled, self.link == .connected {
                do {
                    try await Task.sleep(for: .seconds(5))
                    _ = try await self.ble.execute(.heartbeat)
                } catch {
                    if !Task.isCancelled { self.lost(error) }
                    return
                }
            }
        }
    }

    enum ContactAction { case toggle, on, off }
    func contact(_ action: ContactAction = .toggle) async throws {
        guard link == .connected, !busy, !starting, !releasing else { throw MotoError.disconnected }
        busy = true
        defer { busy = false }
        do {
            try await syncStatus()
            let shouldIgnite = action == .toggle ? !status.contacto : action == .on
            if shouldIgnite != status.contacto || (action == .off && status.arrancando) {
                _ = try await ble.execute(shouldIgnite ? .ignite : .cut)
            }
            try await syncStatus()
            if prefs.defaults.bool(forKey: "vibrate_on_start") { UIImpactFeedbackGenerator(style: .medium).impactOccurred() }
        } catch {
            if case MotoError.rejected = error { message = error.localizedDescription }
            else { lost(error) }
            throw error
        }
    }

    @discardableResult
    func beginStart() -> Bool {
        guard link == .connected, !busy, !starting, !releasing, !releaseDue, !status.arrancando else { return false }
        starting = true
        releaseDue = true
        backgroundTime = UIApplication.shared.beginBackgroundTask(withName: "Soltar arranque") { [weak self] in
            Task { @MainActor in self?.finishStart() }
        }
        if prefs.defaults.bool(forKey: "vibrate_on_start") { haptics.start() }
        starter.begin { [weak self] result in
            guard let self else { return }
            if case .failure(let error) = result, !(error is CancellationError) {
                self.message = error.localizedDescription
                self.resolveTimed(.failure(error))
                self.finishStart()
            }
        }
        return starting
    }

    func finishStart() {
        guard starting else { return }
        starting = false
        releasing = true
        haptics.stop()
        timer?.cancel()
        starter.release { [weak self] result in
            guard let self else { return }
            self.releasing = false
            if self.backgroundTime != .invalid {
                UIApplication.shared.endBackgroundTask(self.backgroundTime)
                self.backgroundTime = .invalid
            }
            switch result {
            case .success:
                self.releaseDue = false
                self.resolveTimed(.success(()))
            case .failure(let error):
                self.resolveTimed(.failure(error))
                self.lost(error)
            }
        }
    }

    func timedStart() async throws {
        guard beginStart() else { throw MotoError.unavailable("Arranque no disponible.") }
        try await withTaskCancellationHandler {
            try await withCheckedThrowingContinuation { continuation in
                timedResult = continuation
                timer = Task {
                    do { try await Task.sleep(for: .milliseconds(1300)) } catch { return }
                    self.finishStart()
                }
            }
        } onCancel: { Task { @MainActor in self.finishStart() } }
    }
    private func resolveTimed(_ result: Result<Void, Error>) {
        timedResult?.resume(with: result)
        timedResult = nil
    }

    func publishActivity() {
        let state = TharixActivity.ContentState(connected: link == .connected,
                                               contact: status.contacto, starting: status.arrancando)
        if TharixActivity.storeSnapshot(link == .connected ? state : TharixActivity.offline) {
            if #available(iOS 18.0, *) { ControlCenter.shared.reloadControls(ofKind: TharixActivity.controlKind) }
        }
        guard cockpit, prefs.defaults.bool(forKey: "live_activity"), link != .disconnected else {
            activities.end()
            return
        }
        activities.show(name: name, state: state)
    }

    func forget() async {
        generation += 1
        recovery?.cancel(); recovery = nil
        heartbeat?.cancel()
        let hadLink = link == .connected
        link = .disconnected
        busy = true
        finishStart()
        if hadLink { _ = try? await ble.execute(.disconnect) }
        ble.close()
        publishActivity()
        do { try KeychainStore.delete(); message = "" } catch { message = error.localizedDescription }
        prefs.forget()
        deviceID = nil; sessionPIN = nil
        status = .offline
        releaseDue = false
        cockpit = false; settings = false; busy = false
        ble.scan()
    }
}
