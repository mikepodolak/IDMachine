import SwiftUI
import UIKit

/// Build step 1: the shell. The shared transport, SCAPE's real engine playing its demos, a track picker and
/// scale-degree pads to audition the selected track. World, Sequence and Sound come next (see the plan); their
/// tabs are shown but not yet open.
struct RootView: View {
    @Environment(ProjectStore.self) private var store

    var body: some View {
        VStack(spacing: 0) {
            Header()
            TransportBar()
            Divider().overlay(Theme.line)
            ScrollView {
                VStack(alignment: .leading, spacing: 24) {
                    DemoList()
                    TrackPicker()
                }
                .padding(.horizontal, Theme.inset)
                .padding(.vertical, 16)
            }
            Divider().overlay(Theme.line)
            AuditionPads()
                .padding(Theme.inset)
            Divider().overlay(Theme.line)
            PlaceBar()
        }
        .background(Theme.canvas.ignoresSafeArea())
        .foregroundStyle(Theme.ink)
        .defersSystemGestures(on: .bottom)   // (the home bar's gesture would hold back touches on the pads)
    }
}

// MARK: - header and transport

private struct Header: View {
    @Environment(ProjectStore.self) private var store
    var body: some View {
        HStack(spacing: 8) {
            MarkShape().fill(Theme.ink).frame(width: 32, height: 24).accessibilityHidden(true)
            Text("NOLVE").font(.system(size: 20, weight: .bold)).kerning(-0.3)
            Spacer()
            Text(verbatim: "CPU \(store.cpu)%").font(Theme.labelFont()).foregroundStyle(Theme.secondary)
                .accessibilityLabel("Engine load \(store.cpu) percent")
        }
        .padding(.horizontal, Theme.inset)
        .frame(height: 52)
    }
}

private struct TransportBar: View {
    @Environment(ProjectStore.self) private var store
    var body: some View {
        HStack(spacing: 0) {
            Button(action: store.togglePlay) {
                Image(systemName: store.transport.playing ? "stop.fill" : "play.fill")
                    .font(.system(size: 18, weight: .bold))
                    .foregroundStyle(Theme.canvas)
                    .frame(width: 64, height: 56)
                    .background(Theme.action)
            }
            .accessibilityLabel(store.transport.playing ? "Stop" : "Play")
            cell(value: "\(store.transport.bpm)", unit: "BPM", label: "Tempo \(store.transport.bpm) beats per minute")
            cell(value: store.keyName, unit: store.transport.scale, label: "Key \(store.keyName) \(store.transport.scale)")
            cell(value: store.position, unit: "", label: "Position bar \(store.transport.bar) beat \(store.transport.beat)")
                .foregroundStyle(store.transport.playing ? Theme.action : Theme.ink)
        }
        .frame(height: 56)
        .overlay(alignment: .top) { Rectangle().fill(Theme.line).frame(height: 1) }
    }

    private func cell(value: String, unit: String, label: String) -> some View {
        HStack(alignment: .firstTextBaseline, spacing: 4) {
            Text(value).font(Theme.valueFont()).monospacedDigit()
            if !unit.isEmpty { Text(unit).font(Theme.labelFont()).foregroundStyle(Theme.secondary) }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .overlay(alignment: .leading) { Rectangle().fill(Theme.line).frame(width: 1) }
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(label)
    }
}

// MARK: - working area

private struct DemoList: View {
    @Environment(ProjectStore.self) private var store
    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            SectionLabel(left: "SCAPE / DEMOS", right: "ENGINE CHECK")
            ForEach(Array(store.demos.enumerated()), id: \.offset) { i, name in
                let on = i == store.demo
                Button { store.loadDemo(i) } label: {
                    HStack {
                        Text(String(format: "%02d", i)).font(Theme.labelFont()).foregroundStyle(Theme.secondary)
                            .frame(width: 32, alignment: .leading)
                        Text(name).font(Theme.valueFont()).foregroundStyle(on ? Theme.focus : Theme.ink)
                        Spacer()
                        if on { Text("LOADED").font(Theme.labelFont()).foregroundStyle(Theme.focus) }
                    }
                    .frame(minHeight: Theme.touch)
                    .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .overlay(alignment: .bottom) { Rectangle().fill(Theme.line).frame(height: 1) }
                .accessibilityLabel("\(name)\(on ? ", loaded" : "")")
                .accessibilityHint("Loads this demo")
            }
        }
    }
}

private struct TrackPicker: View {
    @Environment(ProjectStore.self) private var store
    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            SectionLabel(left: "TRACK", right: store.tracks[store.track])
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 4), spacing: 6) {
                ForEach(0..<store.tracks.count, id: \.self) { t in
                    let on = t == store.track
                    Button { store.selectTrack(t) } label: {
                        Text(store.tracks[t]).font(Theme.actionFont())
                            .frame(maxWidth: .infinity, minHeight: Theme.touch)
                            .foregroundStyle(on ? Theme.canvas : Theme.ink)
                            .background(on ? Theme.focus : Theme.panel)
                            .overlay { Rectangle().stroke(on ? Theme.focus : Theme.line, lineWidth: 1) }
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("Track \(t + 1), \(store.tracks[t])")
                    .accessibilityAddTraits(on ? .isSelected : [])
                }
            }
        }
    }
}

// MARK: - thumb zone

private struct AuditionPads: View {
    @Environment(ProjectStore.self) private var store
    private let degrees = ["1", "2", "3", "4", "5", "6", "7", "8"]
    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            SectionLabel(left: "\(store.keyName) \(store.transport.scale) / SCALE", right: "HOLD TO HEAR")
            HStack(spacing: 4) {
                ForEach(0..<degrees.count, id: \.self) { d in
                    Pad(label: degrees[d]) { down in store.audition(degree: d, down: down) }
                }
            }
            .frame(height: 64)
        }
    }
}

private struct Pad: View {
    let label: String
    let play: (Bool) -> Void
    @State private var down = false
    var body: some View {
        Text(label).font(Theme.valueFont())
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .foregroundStyle(down ? Theme.canvas : Theme.ink)
            .background(down ? Theme.focus : Theme.panel)
            .overlay { Rectangle().stroke(down ? Theme.focus : Theme.line, lineWidth: 1) }
            .animation(.easeOut(duration: Theme.press), value: down)
            .overlay { TouchArea { on in
                guard on != down else { return }
                down = on
                play(on)
            } }
            .accessibilityElement()
            .accessibilityLabel("Scale degree \(label)")
            .accessibilityAddTraits(.isButton)
            .accessibilityAction { play(true); DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { play(false) } }
    }
}

private struct PlaceBar: View {
    var body: some View {
        HStack {
            place("WORLD", on: true)
            place("SEQUENCE", on: false)
            place("SOUND", on: false)
        }
        .frame(height: 56)
    }

    private func place(_ name: String, on: Bool) -> some View {
        VStack(spacing: 4) {
            Text(name).font(Theme.labelFont())
            Rectangle().frame(width: 24, height: 2).opacity(on ? 1 : 0)
        }
        .foregroundStyle(on ? Theme.action : Theme.secondary.opacity(0.5))
        .frame(maxWidth: .infinity)
        .accessibilityLabel(on ? "\(name), current" : "\(name), not built yet")
    }
}

private struct SectionLabel: View {
    let left: String, right: String
    var body: some View {
        HStack {
            Text(left)
            Spacer()
            Text(right)
        }
        .font(Theme.labelFont())
        .foregroundStyle(Theme.secondary)
        .padding(.bottom, 4)
    }
}

/// Touch down and up the moment they happen. (SwiftUI's gestures wait to tell a tap from a drag or a scroll;
/// an instrument's pads can't.)
struct TouchArea: UIViewRepresentable {
    let onChange: (Bool) -> Void

    func makeUIView(context: Context) -> TouchView {
        let view = TouchView()
        view.onChange = onChange
        return view
    }

    func updateUIView(_ view: TouchView, context: Context) { view.onChange = onChange }

    final class TouchView: UIView {
        var onChange: ((Bool) -> Void)?
        override init(frame: CGRect) {
            super.init(frame: frame)
            backgroundColor = .clear
            isExclusiveTouch = false
        }
        required init?(coder: NSCoder) { fatalError("not from a storyboard") }
        override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) { onChange?(true) }
        override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { onChange?(false) }
        override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) { onChange?(false) }
    }
}
