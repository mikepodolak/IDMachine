import AVFoundation

/// Runs the engine on the audio thread: one source node that asks `nv_render` for every block.
/// The engine keeps its own musical clock (44.1 kHz); AVAudioEngine converts to the device's rate.
final class AudioHost {
    private let engine = AVAudioEngine()
    private var source: AVAudioSourceNode?
    private let format = AVAudioFormat(standardFormatWithSampleRate: 44_100, channels: 2)!

    func start() {
        configureSession()
        let node = AVAudioSourceNode(format: format) { _, _, frameCount, bufferList -> OSStatus in
            let buffers = UnsafeMutableAudioBufferListPointer(bufferList)
            guard buffers.count >= 2,
                  let left = buffers[0].mData?.assumingMemoryBound(to: Float.self),
                  let right = buffers[1].mData?.assumingMemoryBound(to: Float.self) else { return noErr }
            nv_render(left, right, frameCount)
            return noErr
        }
        source = node
        engine.attach(node)
        engine.connect(node, to: engine.mainMixerNode, format: format)
        observe()
        run()
    }

    private func configureSession() {
        let session = AVAudioSession.sharedInstance()
        do {
            try session.setCategory(.playback, mode: .default, options: [.mixWithOthers])
            try session.setPreferredIOBufferDuration(128.0 / 44_100.0)   // about 3 ms: pads answer at once
            try session.setActive(true)
        } catch {
            print("Nolve: audio session: \(error)")
        }
    }

    private func run() {
        guard !engine.isRunning else { return }
        do {
            try engine.start()
        } catch {
            print("Nolve: audio engine: \(error)")
        }
    }

    /// Calls, other apps and route changes stop the engine; it starts again when they are over.
    private func observe() {
        let center = NotificationCenter.default
        center.addObserver(forName: AVAudioSession.interruptionNotification, object: nil, queue: .main) { [weak self] note in
            guard let raw = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
                  AVAudioSession.InterruptionType(rawValue: raw) == .ended else { return }
            try? AVAudioSession.sharedInstance().setActive(true)
            self?.run()
        }
        center.addObserver(forName: .AVAudioEngineConfigurationChange, object: engine, queue: .main) { [weak self] _ in
            self?.run()
        }
    }
}
