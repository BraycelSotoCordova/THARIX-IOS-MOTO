import ActivityKit
import Foundation

struct TharixActivity: ActivityAttributes {
    struct ContentState: Codable, Hashable {
        let connected: Bool
        let contact: Bool
        let starting: Bool
    }
    let deviceName: String

    static let controlKind = "com.tharix.controller.contact"
    static let offline = ContentState(connected: false, contact: false, starting: false)
    private static let store = UserDefaults(suiteName: "group.com.tharix.controller")
    private static let key = "last_confirmed_moto_state"

    static var snapshot: ContentState {
        guard let data = store?.data(forKey: key),
              let state = try? JSONDecoder().decode(ContentState.self, from: data) else { return offline }
        return state
    }

    static func storeSnapshot(_ state: ContentState) -> Bool {
        guard snapshot != state, let data = try? JSONEncoder().encode(state) else { return false }
        store?.set(data, forKey: key)
        return true
    }
}
