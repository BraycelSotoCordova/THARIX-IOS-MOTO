import Foundation
@preconcurrency import CoreBluetooth
import Combine

enum BLEConstants {
    static let service = CBUUID(string: "4faf0001-5448-4152-4958-000000000001")
    static let rx = CBUUID(string: "4faf0002-5448-4152-4958-000000000001")
    static let tx = CBUUID(string: "4faf0003-5448-4152-4958-000000000001")
    static let state = CBUUID(string: "4faf0004-5448-4152-4958-000000000001")
}

struct NearbyMoto: Identifiable, Equatable {
    let id: UUID
    let name: String
}

@MainActor
final class BLEMotoService: NSObject, ObservableObject, MotoTransportProtocol,
                            @preconcurrency CBCentralManagerDelegate, @preconcurrency CBPeripheralDelegate {
    @Published private(set) var devices: [NearbyMoto] = []
    @Published private(set) var availability = "Preparando Bluetooth…"
    var onStatus: ((MotoStatus) -> Void)?
    var onDrop: ((Error) -> Void)?
    private var central: CBCentralManager!
    private var known: [UUID: CBPeripheral] = [:]
    private var retiring: Set<UUID> = []
    private var peripheral: CBPeripheral?
    private var wanted: UUID?
    private(set) var ready = false
    private var starterMayBeOn = false
    private var opening: CheckedContinuation<Void, Error>?
    private var openTimer: Task<Void, Never>?
    private var scanTimer: Task<Void, Never>?
    private var rx: CBCharacteristic?
    private var tx: CBCharacteristic?
    private var state: CBCharacteristic?
    private var txFrames = FrameBuffer(), stateFrames = FrameBuffer()

    private final class Request {
        let command: MotoCommand
        let complete: (Result<MotoStatus?, Error>) -> Void
        var timeout: Task<Void, Never>?
        init(_ command: MotoCommand, _ complete: @escaping (Result<MotoStatus?, Error>) -> Void) {
            self.command = command
            self.complete = complete
        }
    }
    private var queued: [Request] = []
    // The firmware replies in write order. Only an urgent release may bypass an outstanding ACK.
    private var sent: [Request] = []

    override init() {
        super.init()
        central = CBCentralManager(delegate: self, queue: .main, options: [
            CBCentralManagerOptionRestoreIdentifierKey: "com.tharix.central",
            CBCentralManagerOptionShowPowerAlertKey: true
        ])
    }

    func scan() {
        guard central.state == .poweredOn else { return }
        central.scanForPeripherals(withServices: [BLEConstants.service])
        scanTimer?.cancel()
        scanTimer = Task {
            do { try await Task.sleep(for: .seconds(8)) } catch { return }
            self.central.stopScan()
        }
    }

    func connect(_ id: UUID) async throws {
        if ready, peripheral?.identifier == id { return }
        guard opening == nil else { throw MotoError.unavailable("Vinculación en curso.") }
        guard [.unknown, .resetting, .poweredOn].contains(central.state) else { throw MotoError.unavailable(availability) }
        try await withCheckedThrowingContinuation { continuation in
            opening = continuation
            wanted = id
            openTimer = Task {
                do { try await Task.sleep(for: .seconds(10)) } catch { return }
                self.close(MotoError.timeout)
            }
            locate()
        }
    }

    private func locate() {
        guard let id = wanted, central.state == .poweredOn, !retiring.contains(id), peripheral == nil else { return }
        guard let device = known[id] ?? central.retrievePeripherals(withIdentifiers: [id]).first else {
            scan()
            return
        }
        peripheral = device
        device.delegate = self
        central.stopScan()
        if device.state == .connected { discover(device) }
        else { central.connect(device) }
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        switch central.state {
        case .poweredOn:
            availability = ""
            if wanted != nil { locate() } else { scan() }
        case .unknown, .resetting: availability = "Preparando Bluetooth…"
        default:
            availability = central.state == .unauthorized ? "Permite Bluetooth en Ajustes del iPhone." : "Bluetooth no disponible. Comprueba que esté encendido."
            devices.removeAll()
            known.removeAll()
            retiring.removeAll()
            let wasOpen = ready
            let error = MotoError.unavailable(availability)
            close(error)
            if wasOpen { onDrop?(error) }
        }
    }

    func centralManager(_ central: CBCentralManager, willRestoreState dict: [String: Any]) {
        let prefs = AppPreferences()
        for device in dict[CBCentralManagerRestoredStatePeripheralsKey] as? [CBPeripheral] ?? [] {
            if device.identifier == prefs.savedID, prefs.defaults.bool(forKey: "auto_reconnect"),
               PinLockoutManager(defaults: prefs.defaults).until <= Date(), KeychainStore.read() != nil {
                known[device.identifier] = device
                device.delegate = self
            } else { central.cancelPeripheralConnection(device) }
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover device: CBPeripheral,
                        advertisementData: [String: Any], rssi RSSI: NSNumber) {
        known[device.identifier] = device
        let name = advertisementData[CBAdvertisementDataLocalNameKey] as? String ?? device.name ?? "Moto Tharix"
        let item = NearbyMoto(id: device.identifier, name: name)
        if let i = devices.firstIndex(where: { $0.id == item.id }) { devices[i] = item }
        else { devices.append(item) }
        if wanted == device.identifier { locate() }
    }

    private func discover(_ device: CBPeripheral) {
        device.delegate = self
        device.discoverServices([BLEConstants.service])
    }
    func centralManager(_ central: CBCentralManager, didConnect device: CBPeripheral) {
        guard device === peripheral else { central.cancelPeripheralConnection(device); return }
        discover(device)
    }
    func centralManager(_ central: CBCentralManager, didFailToConnect device: CBPeripheral, error: Error?) {
        ended(device, error: error)
    }
    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral device: CBPeripheral, error: Error?) {
        ended(device, error: error)
    }
    private func ended(_ device: CBPeripheral, error: Error?) {
        if retiring.remove(device.identifier) != nil { locate(); return }
        guard device === peripheral else { return }
        let wasReady = ready
        let reason = error ?? MotoError.disconnected
        close(reason)
        if wasReady { onDrop?(reason) }
    }

    func peripheral(_ p: CBPeripheral, didDiscoverServices error: Error?) {
        guard p === peripheral else { return }
        guard error == nil, let service = p.services?.first(where: { $0.uuid == BLEConstants.service }) else {
            close(error ?? MotoError.unavailable("Servicio Tharix no disponible.")); return
        }
        p.discoverCharacteristics([BLEConstants.rx, BLEConstants.tx, BLEConstants.state], for: service)
    }
    func peripheral(_ p: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard p === peripheral else { return }
        let chars = service.characteristics ?? []
        rx = chars.first { $0.uuid == BLEConstants.rx }
        tx = chars.first { $0.uuid == BLEConstants.tx }
        state = chars.first { $0.uuid == BLEConstants.state }
        guard error == nil, rx != nil, let tx, let state else { close(error ?? MotoError.invalidReply); return }
        p.setNotifyValue(true, for: tx)
        p.setNotifyValue(true, for: state)
    }
    func peripheral(_ p: CBPeripheral, didUpdateNotificationStateFor c: CBCharacteristic, error: Error?) {
        guard p === peripheral else { return }
        guard error == nil, c.isNotifying else { interrupt(error ?? MotoError.disconnected); return }
        guard tx?.isNotifying == true, state?.isNotifying == true else { return }
        ready = true
        openTimer?.cancel()
        opening?.resume()
        opening = nil
    }

    func send(_ command: MotoCommand, completion: @escaping (Result<MotoStatus?, Error>) -> Void) {
        guard ready else { completion(.failure(MotoError.disconnected)); return }
        let request = Request(command, completion)
        if command == .releaseStarter {
            let obsolete = queued.filter { $0.command == .start }
            queued.removeAll { $0.command == .start }
            write(request)
            for pending in obsolete { pending.complete(.failure(CancellationError())) }
        } else {
            queued.append(request)
            pump()
        }
    }
    private func pump() {
        guard ready, sent.isEmpty, !queued.isEmpty else { return }
        write(queued.removeFirst())
    }
    private func write(_ request: Request) {
        guard let p = peripheral, let rx else { request.complete(.failure(MotoError.disconnected)); return }
        let data = Data((request.command.wire + "\n").utf8)
        guard data.count <= p.maximumWriteValueLength(for: .withResponse) else {
            request.complete(.failure(MotoError.invalidReply)); pump(); return
        }
        sent.append(request)
        if request.command == .start { starterMayBeOn = true }
        request.timeout = Task {
            do { try await Task.sleep(for: .seconds(4)) } catch { return }
            self.interrupt(MotoError.timeout)
        }
        p.writeValue(data, for: rx, type: .withResponse)
    }
    func peripheral(_ p: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        if p === peripheral, let error { interrupt(error) }
    }
    func peripheral(_ p: CBPeripheral, didUpdateValueFor c: CBCharacteristic, error: Error?) {
        guard p === peripheral else { return }
        if let error { interrupt(error); return }
        guard let data = c.value else { return }
        do {
            if c.uuid == BLEConstants.state {
                for frame in try stateFrames.consume(data) {
                    onStatus?(try JSONDecoder().decode(MotoStatus.self, from: frame))
                }
            } else if c.uuid == BLEConstants.tx {
                for frame in try txFrames.consume(data) {
                    guard let request = sent.first else { throw MotoError.invalidReply }
                    let result: Result<MotoStatus?, Error>
                    do { result = .success(try Reply.validate(frame, for: request.command)) }
                    catch MotoError.rejected(let code, let left, let seconds) {
                        result = .failure(MotoError.rejected(code, left, seconds))
                    }
                    _ = sent.removeFirst()
                    request.timeout?.cancel()
                    if case .success = result, [.releaseStarter, .cut, .disconnect].contains(request.command) {
                        starterMayBeOn = false
                    }
                    request.complete(result)
                    pump()
                }
            }
        } catch { interrupt(error) }
    }

    private func interrupt(_ error: Error) {
        let wasReady = ready
        close(error)
        if wasReady { onDrop?(error) }
    }

    func close(_ reason: Error = MotoError.disconnected) {
        let previous = peripheral
        if starterMayBeOn, let p = previous, let rx, p.state == .connected, central.state == .poweredOn {
            p.writeValue(Data((MotoCommand.releaseStarter.wire + "\n").utf8), for: rx, type: .withResponse)
        }
        starterMayBeOn = false
        peripheral = nil
        ready = false
        wanted = nil
        openTimer?.cancel()
        scanTimer?.cancel()
        if central.state == .poweredOn { central.stopScan() }
        rx = nil; tx = nil; state = nil
        txFrames = FrameBuffer(); stateFrames = FrameBuffer()
        let pending = sent + queued
        sent.removeAll(); queued.removeAll()
        if let p = previous, p.state != .disconnected, central.state == .poweredOn {
            retiring.insert(p.identifier)
            central.cancelPeripheralConnection(p)
        }
        opening?.resume(throwing: reason)
        opening = nil
        for item in pending {
            item.timeout?.cancel()
            item.complete(.failure(reason))
        }
    }
}
