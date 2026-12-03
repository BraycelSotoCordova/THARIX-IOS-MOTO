import XCTest
@testable import Tharix

@MainActor
private final class RecordingTransport: MotoTransportProtocol {
    var commands: [MotoCommand] = []
    var online = true
    func send(_ command: MotoCommand, completion: @escaping (Result<MotoStatus?, Error>) -> Void) {
        commands.append(command)
        if !online { completion(.failure(MotoError.disconnected)) }
        // Keep the start ACK outstanding until after the simulated gesture cancellation.
    }
}

final class StarterControlTests: XCTestCase {
    func testCancelReleasesOnceEvenBeforeStartAck() async {
        await MainActor.run {
            let transport = RecordingTransport()
            let control = StarterControl(transport: transport)
            XCTAssertTrue(control.begin { _ in })
            XCTAssertFalse(control.begin { _ in })
            control.release { _ in }
            control.release { _ in }
            XCTAssertEqual(transport.commands, [.start, .releaseStarter])
            XCTAssertFalse(control.requested)
        }
    }
    func testLinkLossAttemptsReleaseAndResetsGesture() async {
        await MainActor.run {
            let transport = RecordingTransport()
            let control = StarterControl(transport: transport)
            control.begin { _ in }
            transport.online = false
            var sawFailure = false
            control.release { result in if case .failure = result { sawFailure = true } }
            XCTAssertTrue(sawFailure)
            XCTAssertEqual(transport.commands.last, .releaseStarter)
            XCTAssertFalse(control.requested)
        }
    }
}
