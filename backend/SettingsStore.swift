import Foundation

final class AppPreferences {
    static let group = "group.com.tharix.controller"
    let defaults: UserDefaults
    init(defaults: UserDefaults = UserDefaults(suiteName: AppPreferences.group)!) {
        self.defaults = defaults
        defaults.register(defaults: ["auto_reconnect": true, "vibrate_on_start": true, "live_activity": true])
    }
    var savedID: UUID? { defaults.string(forKey: "saved_peripheral_uuid").flatMap(UUID.init(uuidString:)) }
    var savedName: String? { defaults.string(forKey: "saved_name") }
    func remember(_ id: UUID, name: String) {
        defaults.set(id.uuidString, forKey: "saved_peripheral_uuid")
        defaults.set(name, forKey: "saved_name")
    }
    func forget() {
        defaults.removeObject(forKey: "saved_peripheral_uuid")
        defaults.removeObject(forKey: "saved_name")
    }
}

struct PinLockoutManager {
    let defaults: UserDefaults
    var until: Date { defaults.object(forKey: "pin_lockout_until") as? Date ?? .distantPast }
    func failed(remoteSeconds: Int? = nil, now: Date = Date()) {
        let round = min(3, max(0, defaults.integer(forKey: "pin_security_round")))
        let failures = defaults.integer(forKey: "pin_security_fails") + 1
        if remoteSeconds != nil || failures >= [4, 3, 1, 1][round] {
            let seconds = remoteSeconds ?? [20, 40, 180, 3600][round]
            defaults.set(now.addingTimeInterval(Double(seconds)), forKey: "pin_lockout_until")
            defaults.set(min(3, round + 1), forKey: "pin_security_round")
            defaults.set(0, forKey: "pin_security_fails")
        } else { defaults.set(failures, forKey: "pin_security_fails") }
    }
    func reset() {
        for key in ["pin_security_round", "pin_security_fails", "pin_lockout_until"] { defaults.removeObject(forKey: key) }
    }
}
