import SwiftUI

@main
struct NolveApp: App {
    @State private var store = ProjectStore()
    @Environment(\.scenePhase) private var phase
    private let audio = AudioHost()

    init() {
        audio.start()
    }

    var body: some Scene {
        WindowGroup {
            RootView()
                .environment(store)
                .preferredColorScheme(.dark)
        }
        .onChange(of: phase) { _, now in
            if now != .active { store.save() }   // keep the project whenever the app leaves the screen
        }
    }
}
