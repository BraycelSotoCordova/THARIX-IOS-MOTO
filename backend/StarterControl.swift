import Foundation

/// Submits the release synchronously even if the start acknowledgement is outstanding.
@MainActor
final class StarterControl {
    private let transport: MotoTransportProtocol
    private(set) var requested = false
    init(transport: MotoTransportProtocol) { self.transport = transport }

    @discardableResult
    func begin(_ completion: @escaping (Result<MotoStatus?, Error>) -> Void) -> Bool {
        guard !requested else { return false }
        requested = true
        transport.send(.start, completion: completion)
        return true
    }

    func release(_ completion: @escaping (Result<MotoStatus?, Error>) -> Void) {
        guard requested else { return }
        requested = false
        transport.send(.releaseStarter, completion: completion)
    }
}
