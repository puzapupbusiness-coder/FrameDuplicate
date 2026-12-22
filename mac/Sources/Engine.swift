import AppKit
import CoreGraphics
import QuartzCore
import ScreenCaptureKit

struct GameWindow: Identifiable, Equatable {
    let id: CGWindowID
    let title: String
    let appName: String
    let pid: pid_t
    let icon: NSImage?
    static func == (a: GameWindow, b: GameWindow) -> Bool { a.id == b.id && a.title == b.title }
}

/// Draws on its own thread. On the main thread every busy moment of the panel or the system showed as a hitch.
final class Renderer: NSObject {
    private let pipeline: Pipeline
    private let layer: CAMetalLayer
    private let multiplier: Int
    private var link: CADisplayLink?
    private var loop: CFRunLoop?
    private let lock = NSLock()
    private var on = false
    private var ended = false
    private var count = 0
    private var half = false

    init(pipeline: Pipeline, layer: CAMetalLayer, multiplier: Int, link make: (Renderer) -> CADisplayLink) {
        self.pipeline = pipeline
        self.layer = layer
        self.multiplier = multiplier
        super.init()
        let l = make(self)
        l.preferredFrameRateRange = CAFrameRateRange(minimum: 60, maximum: 240, preferred: 240)
        link = l
        let t = Thread { [self] in
            lock.lock()
            loop = CFRunLoopGetCurrent()
            let stop = ended
            lock.unlock()
            if !stop {
                l.add(to: .current, forMode: .default)
                CFRunLoopRun()
            }
            l.invalidate()      // also releases self
        }
        t.name = "FrameDuplicate draw"
        t.qualityOfService = .userInteractive
        t.start()
    }

    func show(_ visible: Bool) {
        lock.lock()
        on = visible
        lock.unlock()
    }

    /// Auto only: draw at every second refresh
    func setHalfRate(_ yes: Bool) {
        lock.lock()
        half = yes
        lock.unlock()
    }

    /// Display refreshes since the start
    var refreshes: Int {
        lock.lock()
        defer { lock.unlock() }
        return count
    }

    func end() {
        lock.lock()
        ended = true
        on = false
        let l = loop
        lock.unlock()
        if let l = l { CFRunLoopStop(l) }
    }

    @objc func tick(_ l: CADisplayLink) {
        lock.lock()
        count += 1
        let draw = on
        let skip = half && count % 2 == 1
        lock.unlock()
        guard draw else { return }
        autoreleasepool {
            _ = pipeline.render(to: layer, target: l.targetTimestamp, refresh: max(l.duration, 1.0 / 240.0), multiplier: multiplier, skip: skip)
        }
    }
}

/// Auto only: when the game alone already reaches the display's refresh rate, extra pictures add nothing but delay.
struct Aside {
    private(set) var active = false
    private var since: Double?

    mutating func update(auto: Bool, gameFPS: Double, displayFPS: Double, now: Double) {
        guard auto, displayFPS > 0 else {
            active = false
            since = nil
            return
        }
        let wanted = gameFPS > displayFPS * (active ? 0.8 : 0.93)
        if wanted == active {
            since = nil
        } else if let s = since {
            if now - s > (wanted ? 3 : 0.6) {
                active = wanted
                since = nil
            }
        } else {
            since = now
        }
    }
}

/// Runs one session: capture → pipeline → overlay
@MainActor
final class Engine: NSObject {
    private let pipeline: Pipeline
    private var capture: Capture?
    private let view: OverlayView
    private let window: OverlayWindow
    private var renderer: Renderer?
    private var timer: Timer?
    private var activity: NSObjectProtocol?
    private var target: GameWindow?
    private var bounds = CGRect.zero
    private var pixels = CGSize.zero
    private var multiplier = 0
    private var ticks = 0
    private var aside = Aside()
    private var hiddenTicks = 0
    private var asking = false
    private var session = 0
    private let watcher = DispatchQueue(label: "frameduplicate.watch", qos: .userInitiated)

    var showStats = true
    var look = Enhancement() { didSet { pipeline.setLook(look) } }
    var halfRate = false { didSet { renderer?.setHalfRate(halfRate) } }
    var onStats: ((PipelineStats, Bool) -> Void)?
    var onStop: ((String?) -> Void)?

    init(shaderSource: String) throws {
        pipeline = try Pipeline(shaderSource: shaderSource, pixelFormat: .bgra8Unorm)
        view = OverlayView(device: pipeline.device)
        window = OverlayWindow(view: view)
        super.init()
    }

    static func windows() async throws -> [(info: GameWindow, window: SCWindow)] {
        let content = try await SCShareableContent.excludingDesktopWindows(true, onScreenWindowsOnly: false)
        let own = ProcessInfo.processInfo.processIdentifier
        return content.windows.compactMap { w in
            guard let a = w.owningApplication, a.processID != own, w.windowLayer == 0,
                  w.frame.width >= 320, w.frame.height >= 200,
                  let running = NSRunningApplication(processIdentifier: a.processID),
                  running.activationPolicy == .regular else { return nil }
            let title = w.title ?? ""
            if title.isEmpty && !w.isOnScreen { return nil }
            return (GameWindow(id: w.windowID, title: title.isEmpty ? a.applicationName : title,
                               appName: a.applicationName, pid: a.processID, icon: running.icon), w)
        }
    }

    /// Position and state of a window. Core Graphics counts from the top left of the main display.
    nonisolated private static func query(_ id: CGWindowID) -> (bounds: CGRect, onScreen: Bool)? {
        guard let list = CGWindowListCopyWindowInfo([.optionIncludingWindow], id) as? [[String: Any]],
              let info = list.first(where: { ($0[kCGWindowNumber as String] as? NSNumber)?.uint32Value == id }),
              let dict = info[kCGWindowBounds as String] as? NSDictionary,
              let rect = CGRect(dictionaryRepresentation: dict as CFDictionary) else { return nil }
        return (rect, (info[kCGWindowIsOnscreen as String] as? NSNumber)?.boolValue ?? false)
    }

    private static func cocoaRect(_ r: CGRect) -> NSRect {
        let main = NSScreen.screens.first?.frame.height ?? 0
        return NSRect(x: r.minX, y: main - r.maxY, width: r.width, height: r.height)
    }

    private static func scale(at r: NSRect) -> CGFloat {
        let best = NSScreen.screens.max { a, b in
            let x = a.frame.intersection(r), y = b.frame.intersection(r)
            return x.width * x.height < y.width * y.height
        }
        return best?.backingScaleFactor ?? 2
    }

    func start(_ game: GameWindow, window sc: SCWindow, multiplier: Int) async throws {
        guard let now = Engine.query(game.id) else { throw PipelineError(text: "The window is gone.") }
        target = game
        self.multiplier = multiplier
        aside = Aside()
        hiddenTicks = 0
        asking = false
        session += 1
        ticks = 0
        pipeline.reset(profile: GameProfile.pick(app: game.appName, title: game.title), generate: multiplier != 1)
        place(now.bounds)

        let cap = Capture(pipeline: pipeline) { [weak self] reason in
            Task { @MainActor in
                guard let self = self, self.target != nil else { return }
                self.stop(reason: reason)
            }
        }
        do {
            try await cap.start(window: sc, width: Int(pixels.width), height: Int(pixels.height))
        } catch {
            target = nil
            throw error
        }
        capture = cap
        activity = ProcessInfo.processInfo.beginActivity(options: [.userInitiated, .latencyCritical], reason: "Frame generation")

        renderer = Renderer(pipeline: pipeline, layer: view.metal, multiplier: multiplier) { r in
            view.displayLink(target: r, selector: #selector(Renderer.tick(_:)))
        }
        renderer?.setHalfRate(halfRate)
        let t = Timer(timeInterval: 0.1, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.follow() }
        }
        RunLoop.main.add(t, forMode: .common)
        timer = t
        NSRunningApplication(processIdentifier: game.pid)?.activate(options: [])
    }

    func stop(reason: String? = nil) {
        guard target != nil else { return }
        target = nil
        renderer?.end()
        renderer = nil
        timer?.invalidate()
        timer = nil
        capture?.stop()
        capture = nil
        window.orderOut(nil)
        pipeline.reset()
        if let a = activity { ProcessInfo.processInfo.endActivity(a) }
        activity = nil
        onStop?(reason)
    }

    private func place(_ r: CGRect) {
        bounds = r
        let rect = Engine.cocoaRect(r)
        let s = Engine.scale(at: rect)
        pixels = CGSize(width: (r.width * s).rounded(), height: (r.height * s).rounded())
        window.setFrame(rect, display: false)
        view.arrange(points: r.size, scale: s, pixels: pixels)
    }

    /// Ten times a second. Asking the system about windows can take several milliseconds: not on the main thread.
    private func follow() {
        guard let game = target, !asking else { return }
        asking = true
        let id = game.id, run = session
        watcher.async { [weak self] in
            let now = Engine.query(id)
            DispatchQueue.main.async { [weak self] in
                MainActor.assumeIsolated {
                    guard let self = self, self.session == run, self.target != nil else { return }
                    self.asking = false
                    self.update(now, game)
                }
            }
        }
    }

    /// Follow the game window, hide when it is not in front, update the numbers
    private func update(_ found: (bounds: CGRect, onScreen: Bool)?, _ game: GameWindow) {
        guard let now = found else {
            stop()
            return
        }
        if now.bounds != bounds {
            let before = pixels
            place(now.bounds)
            if pixels != before { capture?.resize(width: Int(pixels.width), height: Int(pixels.height)) }
        }
        ticks += 1
        if ticks % 5 == 0 {
            let s = pipeline.stats()
            let screen = Double(window.screen?.maximumFramesPerSecond ?? 60)
            // With an enhancement on, stepping aside would switch it off and on
            aside.update(auto: multiplier == 0 && !look.active, gameFPS: s.gameFPS, displayFPS: screen, now: CACurrentMediaTime())
            let shown = window.isVisible ? s.outputFPS : s.gameFPS
            view.setLabel(showStats ? "\(Int(s.gameFPS.rounded())) → \(Int(shown.rounded())) FPS" : nil)
            var r = s
            r.outputFPS = shown
            onStats?(r, aside.active)
        }
        let front = NSWorkspace.shared.frontmostApplication?.processIdentifier == game.pid
        let useful = multiplier != 1 || look.active      // otherwise we would only copy the game
        let usable = useful && front && now.onScreen && !aside.active && pipeline.hasPicture()
        // One slow moment must not make the overlay flicker: after a real stall it stays away for a second
        if pipeline.isStalled() { hiddenTicks = 10 } else if hiddenTicks > 0 { hiddenTicks -= 1 }
        let visible = usable && hiddenTicks == 0
        renderer?.show(visible)
        if visible != window.isVisible {
            if visible { window.orderFrontRegardless() } else { window.orderOut(nil) }
        }
    }
}
