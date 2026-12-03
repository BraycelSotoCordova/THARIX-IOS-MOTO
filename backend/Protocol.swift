import Foundation

enum MotoCommand: Equatable {
    case pin(String), connect, status, heartbeat, ignite, start, releaseStarter, cut, disconnect
    var wire: String {
        switch self {
        case .pin(let value): return "PIN:" + value
        case .connect: return "CONECTAR"
        case .status: return "STATUS"
        case .heartbeat: return "HEARTBEAT"
        case .ignite: return "ENCENDER"
        case .start: return "ARRANCAR"
        case .releaseStarter: return "ARRANCAR_SOLTAR"
        case .cut: return "APAGAR"
        case .disconnect: return "DESCONECTAR"
        }
    }
}

struct MotoStatus: Codable, Equatable {
    let conectado: Bool
    let contacto: Bool
    let arrancando: Bool
    let modo: String
    static let offline = Self(conectado: false, contacto: false, arrancando: false, modo: "app")
}

struct Reply: Decodable {
    let ok: Bool?
    let accion: String?
    let error: String?
    let restantes: Int?
    let segundos: Int?

    static func validate(_ data: Data, for command: MotoCommand) throws -> MotoStatus? {
        let reply = try JSONDecoder().decode(Self.self, from: data)
        if let error = reply.error { throw MotoError.rejected(error, reply.restantes, reply.segundos) }
        if command == .status { return try JSONDecoder().decode(MotoStatus.self, from: data) }
        let expected: String
        if case .pin = command { expected = "pin_ok" } else { expected = command.wire.lowercased() }
        guard reply.ok == true, reply.accion == expected else { throw MotoError.invalidReply }
        return nil
    }
}

enum MotoError: LocalizedError {
    case disconnected, timeout, invalidReply, unavailable(String), rejected(String, Int?, Int?)
    var errorDescription: String? {
        switch self {
        case .disconnected: return "Sin conexión Bluetooth."
        case .timeout: return "La moto no respondió a tiempo."
        case .invalidReply: return "Respuesta inesperada de la moto."
        case .unavailable(let reason): return reason
        case .rejected(let code, let attempts, _):
            switch code {
            case "pin_incorrecto": return "PIN incorrecto." + (attempts.map { " Intentos restantes: \($0)." } ?? "")
            case "bloqueado": return "PIN bloqueado temporalmente."
            case "itag_activo": return "Llave física iTag activa en la moto. Aléjala o apágala para controlar desde la app."
            case "otra_app_activa": return "Otro teléfono está controlando la moto actualmente."
            case "no_autenticado": return "Vuelve a vincular la moto con su PIN."
            case "arranque_en_progreso": return "Hay un arranque en curso."
            default: return "La moto rechazó la operación (\(code))."
            }
        }
    }
}

// The firmware emits flat JSON objects, optionally followed by a newline.
struct FrameBuffer {
    private var bytes = Data()
    mutating func consume(_ chunk: Data) throws -> [Data] {
        var messages: [Data] = []
        for byte in chunk {
            if byte == 10 || byte == 13 {
                guard bytes.isEmpty else { bytes.removeAll(); throw MotoError.invalidReply }
                continue
            }
            bytes.append(byte)
            guard bytes.count <= 4096 else { bytes.removeAll(); throw MotoError.invalidReply }
            if byte == 125 {
                messages.append(bytes)
                bytes.removeAll(keepingCapacity: true)
            }
        }
        return messages
    }
}

struct RecoveryWindow {
    private(set) var failures = 0
    private var first: Date?
    mutating func failed(at now: Date) -> Bool {
        let start = first ?? now
        first = start
        failures += 1
        return failures >= 3 && now.timeIntervalSince(start) >= 17
    }
}

@MainActor
protocol MotoTransportProtocol: AnyObject {
    func send(_ command: MotoCommand, completion: @escaping (Result<MotoStatus?, Error>) -> Void)
}

extension MotoTransportProtocol {
    @MainActor func execute(_ command: MotoCommand) async throws -> MotoStatus? {
        try await withCheckedThrowingContinuation { continuation in
            send(command) { continuation.resume(with: $0) }
        }
    }
}
