// xcode: set sdk=iOS

import SwiftUI

@main
struct DidIApp: App {
    /// This device's own appearance (Settings > This device); never shared
    @AppStorage("appearance") private var appearance = Appearance.system.rawValue
    /// One of each for the whole app: every screen reads the same Home data (one HMHomeManager) and the
    /// same Pill Reminder connection (found once, not on every visit to Settings)
    @State private var home = HomeStore()
    @State private var link = AppLink()

    var body: some Scene {
        WindowGroup {
            Group {
                #if os(iOS)
                PhoneDosesView()
                #elseif os(tvOS)
                TVSplashHost { TVDashboardView() }
                #else
                DosesView()
                #endif
            }
            .preferredColorScheme(Appearance(rawValue: appearance)?.scheme)
            .environment(home)
            .environment(link)
        }
    }
}
