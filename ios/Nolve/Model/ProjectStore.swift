import Foundation
import Observation

/// The one place the interface reads the project from. Build step 1: the engine's transport and demos.
/// Later steps add voices, steps and selection here, never in a view.
@MainActor
@Observable
final class ProjectStore {
    struct Transport: Equatable {
        var playing = false
        var bpm = 0
        var key = 0
        var scale = ""
        var bar = 1, beat = 1, sixteenth = 1
    }

    private(set) var transport = Transport()
    private(set) var demo = 0
    private(set) var track = 0
    private(set) var cpu = 0
    let demos: [String]
    let tracks: [String]

    static let keyNames = ["C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"]

    private var timer: Timer?
    private var saveTimer: Timer?
    private let storeURL: URL

    init() {
        let dir = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        storeURL = dir.appendingPathComponent("scape-store.bin")
        if let saved = try? Data(contentsOf: storeURL) {
            saved.withUnsafeBytes { nv_boot($0.bindMemory(to: UInt8.self).baseAddress, UInt32($0.count)) }
        } else {
            nv_boot(nil, 0)
        }
        demos = (0..<Int(nv_demo_count())).map { String(cString: nv_demo_name(Int32($0))) }
        tracks = (0..<8).map { String(cString: nv_track_name(Int32($0))) }
        refresh()
        timer = Timer.scheduledTimer(withTimeInterval: 1.0 / 30.0, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.refresh() }
        }
        saveTimer = Timer.scheduledTimer(withTimeInterval: 10, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.save(onlyIfChanged: true) }
        }
    }

    func refresh() {
        var s = nv_state_t()
        nv_state(&s)
        let next = Transport(playing: s.playing != 0, bpm: Int(s.bpm), key: Int(s.key),
                             scale: String(cString: nv_scale_name(s.scale)),
                             bar: Int(s.bar), beat: Int(s.beat), sixteenth: Int(s.sixteenth))
        if next != transport { transport = next }
        if demo != Int(s.scene) { demo = Int(s.scene) }
        if track != Int(s.track) { track = Int(s.track) }
        if cpu != Int(s.cpu) { cpu = Int(s.cpu) }
    }

    // MARK: commands

    func togglePlay() { nv_play(transport.playing ? 0 : 1) }
    func loadDemo(_ n: Int) { nv_load_demo(Int32(n)) }
    func selectTrack(_ t: Int) { nv_select_track(Int32(t)) }
    func audition(degree: Int, down: Bool) { nv_note(Int32(degree), down ? 1 : 0) }

    // MARK: saving

    func save(onlyIfChanged: Bool = false) {
        if onlyIfChanged && nv_saved_dirty() == 0 { return }
        var len: UInt32 = 0
        guard let bytes = nv_saved(&len) else { return }
        let data = Data(bytes: bytes, count: Int(len))
        try? data.write(to: storeURL, options: .atomic)
    }

    var keyName: String { Self.keyNames[transport.key % 12] }
    var position: String { String(format: "%02d.%d.%d", transport.bar, transport.beat, transport.sixteenth) }
}
