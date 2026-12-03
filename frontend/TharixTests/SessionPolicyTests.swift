import XCTest
@testable import Tharix

final class SessionPolicyTests: XCTestCase {
    func testPenaltyRoundsPersistAndReset() throws {
        let suite = UUID().uuidString
        let defaults = try XCTUnwrap(UserDefaults(suiteName: suite))
        defer { defaults.removePersistentDomain(forName: suite) }
        let lock = PinLockoutManager(defaults: defaults)
        var now = Date(timeIntervalSince1970: 10000)
        for (tries, duration) in [(4, 20), (3, 40), (1, 180), (1, 3600), (1, 3600)] {
            for _ in 0..<(tries - 1) {
                lock.failed(now: now)
                XCTAssertLessThanOrEqual(lock.until, now)
            }
            lock.failed(now: now)
            XCTAssertEqual(PinLockoutManager(defaults: defaults).until.timeIntervalSince(now), Double(duration))
            now = lock.until
        }
        lock.reset()
        XCTAssertLessThan(lock.until, now)
        XCTAssertEqual(defaults.integer(forKey: "pin_security_round"), 0)
        lock.failed(remoteSeconds: 7, now: now)
        XCTAssertEqual(lock.until.timeIntervalSince(now), 7)
    }
    func testMicrocutsRequireBothThresholdsAndResetAfterRecovery() {
        let t = Date()
        var window = RecoveryWindow()
        XCTAssertFalse(window.failed(at: t))
        XCTAssertFalse(window.failed(at: t.addingTimeInterval(2)))
        XCTAssertFalse(window.failed(at: t.addingTimeInterval(16.99)))
        XCTAssertTrue(window.failed(at: t.addingTimeInterval(17)))
        window = RecoveryWindow()
        XCTAssertFalse(window.failed(at: t))
        XCTAssertFalse(window.failed(at: t.addingTimeInterval(18)))
    }
}
