import XCTest
@testable import Tharix

final class ProtocolTests: XCTestCase {
    func testAllFirmwareAcknowledgements() throws {
        let cases: [(MotoCommand, String)] = [
            (.pin("Ab12Z9"), "pin_ok"), (.connect, "conectar"), (.heartbeat, "heartbeat"),
            (.ignite, "encender"), (.start, "arrancar"), (.releaseStarter, "arrancar_soltar"),
            (.cut, "apagar"), (.disconnect, "desconectar")
        ]
        for (command, action) in cases {
            let bytes = Data("{\"ok\":true,\"accion\":\"\(action)\"}\n".utf8)
            var buffer = FrameBuffer()
            var frames: [Data] = []
            for i in stride(from: 0, to: bytes.count, by: 20) {
                frames += try buffer.consume(bytes.subdata(in: i..<min(i + 20, bytes.count)))
            }
            XCTAssertEqual(frames.count, 1)
            XCTAssertNil(try Reply.validate(XCTUnwrap(frames.first), for: command))
        }
    }
    func testInterleavedCharacteristicsAndAdjacentFrames() throws {
        let status = #"{"conectado":true,"contacto":false,"arrancando":false,"modo":"app"}"#
        let bytes = Data(status.utf8)
        var state = FrameBuffer(), tx = FrameBuffer()
        XCTAssertTrue(try state.consume(Data(bytes.prefix(20))).isEmpty)
        let ack = #"{"ok":true,"accion":"heartbeat"}"#
        XCTAssertEqual(try tx.consume(Data((ack + "\n" + ack).utf8)).count, 2)
        let frames = try state.consume(Data(bytes.dropFirst(20)))
        let value = try Reply.validate(XCTUnwrap(frames.first), for: .status)
        XCTAssertEqual(value, MotoStatus(conectado: true, contacto: false, arrancando: false, modo: "app"))
    }
    func testRejectedFramesAndMismatchedReply() {
        for code in ["pin_incorrecto", "bloqueado", "otra_app_activa", "itag_activo", "arranque_en_progreso", "no_autenticado"] {
            let bytes = Data("{\"ok\":false,\"error\":\"\(code)\",\"restantes\":2,\"segundos\":40}".utf8)
            XCTAssertThrowsError(try Reply.validate(bytes, for: .connect)) { error in
                guard case MotoError.rejected(let actual, let attempts, let seconds) = error else {
                    return XCTFail("Tipo de error incorrecto")
                }
                XCTAssertEqual(actual, code)
                XCTAssertEqual(attempts, 2)
                XCTAssertEqual(seconds, 40)
            }
        }
        XCTAssertThrowsError(try Reply.validate(Data(#"{"ok":true,"accion":"arrancar"}"#.utf8), for: .releaseStarter))
        var frames = FrameBuffer()
        XCTAssertThrowsError(try frames.consume(Data("{broken\n".utf8)))
    }
}
