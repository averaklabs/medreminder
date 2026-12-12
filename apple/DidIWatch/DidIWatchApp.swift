import SwiftUI

@main
struct DidIWatchApp: App {
    @State private var home = HomeStore()

    var body: some Scene {
        WindowGroup {
            DosesView()
                .environment(home)
        }
    }
}
