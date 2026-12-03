import ActivityKit
import Foundation

@MainActor
final class ActivityPresenter {
    private var activity = Activity<TharixActivity>.activities.first
    private var pending: Task<Void, Never>?
    private var last: TharixActivity.ContentState?

    func show(name: String, state: TharixActivity.ContentState) {
        let content = ActivityContent(state: state, staleDate: nil)
        if let activity, activity.activityState == .active, activity.attributes.deviceName == name {
            guard last != state else { return }
            last = state
            let before = pending
            pending = Task { await before?.value; await activity.update(content) }
        } else if ActivityAuthorizationInfo().areActivitiesEnabled {
            end()
            activity = try? Activity.request(attributes: TharixActivity(deviceName: name), content: content)
            last = state
        }
    }
    func end() {
        guard let activity else { return }
        let before = pending
        pending = Task { await before?.value; await activity.end(nil, dismissalPolicy: .immediate) }
        self.activity = nil
        last = nil
    }
}
