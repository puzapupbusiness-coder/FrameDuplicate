// Automatic check on a real Mac: picture quality, fixed screen elements, drawing thread.
import AppKit
import CoreVideo
import Metal
import QuartzCore

let W = 1280, H = 720
var failed = false
func check(_ ok: Bool, _ text: String) {
    print(ok ? "ok   " : "FAIL ", text)
    if !ok { failed = true }
}

// A soft random pattern that moves, with a fixed panel and a crosshair on top
let world: [UInt8] = {
    let w = 2600, h = 800
    var seed: UInt32 = 7
    var v = (0..<(w * h)).map { _ -> Float in
        seed = seed &* 1664525 &+ 1013904223
        return Float(seed >> 24)
    }
    for _ in 0..<3 {
        var o = v
        for y in 2..<(h - 2) { for x in 2..<(w - 2) {
            var s: Float = 0
            for j in -2...2 { for i in -2...2 { s += v[(y + j) * w + x + i] } }
            o[y * w + x] = s / 25
        } }
        v = o
    }
    return v.map { UInt8(min(max(($0 - 127) * 6 + 127, 0), 255)) }
}()
func isHud(_ x: Int, _ y: Int) -> Bool {
    (x >= 440 && x < 840 && y >= 660 && y < 704) || (abs(x - 640) < 2 && abs(y - 360) < 10) || (abs(y - 360) < 2 && abs(x - 640) < 10)
}
func pixel(_ x: Int, _ y: Int, _ shift: Int) -> UInt8 {
    if y >= 660 && y < 704 && x >= 440 && x < 840 { return ((x - 440) / 20 + (y - 660) / 11) % 2 == 0 ? 230 : 30 }
    if isHud(x, y) { return 255 }
    return world[(y + 40) * 2600 + x + shift]
}
/// `light` dims the whole picture, `other` shows a different scene
func picture(_ shift: Int, light: Float = 1, other: Bool = false) -> CVPixelBuffer {
    var b: CVPixelBuffer?
    let a = [kCVPixelBufferIOSurfacePropertiesKey as String: [String: Any](), kCVPixelBufferMetalCompatibilityKey as String: true] as [String: Any]
    CVPixelBufferCreate(nil, W, H, kCVPixelFormatType_32BGRA, a as CFDictionary, &b)
    CVPixelBufferLockBaseAddress(b!, [])
    let p = CVPixelBufferGetBaseAddress(b!)!.assumingMemoryBound(to: UInt8.self), row = CVPixelBufferGetBytesPerRow(b!)
    for y in 0..<H { for x in 0..<W {
        let v = shade(x, y, shift, light, other), q = p + y * row + x * 4
        q[0] = v; q[1] = v; q[2] = v; q[3] = 255
    } }
    CVPixelBufferUnlockBaseAddress(b!, [])
    return b!
}

func shade(_ x: Int, _ y: Int, _ shift: Int, _ light: Float, _ other: Bool) -> UInt8 {
    let v = other ? 255 - pixel(W - 1 - x, H - 1 - y, 1100) : pixel(x, y, shift)
    return light == 1 ? v : UInt8(Float(v) * light)
}

let source = try String(contentsOfFile: CommandLine.arguments[1], encoding: .utf8)
let pipeline = try Pipeline(shaderSource: source, pixelFormat: .bgra8Unorm)
print("GPU:", pipeline.device.name)

// Copied out by the GPU: reading a texture directly gives nothing on some Intel Macs
let queue = pipeline.device.makeCommandQueue()!
let copy = pipeline.device.makeBuffer(length: W * H * 4, options: .storageModeShared)!
func read(_ out: MTLTexture) -> UnsafeMutablePointer<UInt8> {
    let cb = queue.makeCommandBuffer()!, blit = cb.makeBlitCommandEncoder()!
    blit.copy(from: out, sourceSlice: 0, sourceLevel: 0, sourceOrigin: MTLOrigin(x: 0, y: 0, z: 0),
              sourceSize: MTLSize(width: W, height: H, depth: 1),
              to: copy, destinationOffset: 0, destinationBytesPerRow: W * 4, destinationBytesPerImage: W * H * 4)
    blit.endEncoding()
    cb.commit()
    cb.waitUntilCompleted()
    return copy.contents().assumingMemoryBound(to: UInt8.self)
}
func quality(_ out: MTLTexture, _ shift: Int, light: Float = 1, other: Bool = false) -> (world: Double, hud: Double) {
    let d = read(out)
    var e = [0.0, 0.0], n = [0.0, 0.0]
    for y in 0..<H { for x in 0..<W {
        let k = isHud(x, y) ? 1 : 0, v = Double(d[(y * W + x) * 4]) - Double(shade(x, y, shift, light, other))
        e[k] += v * v
        n[k] += 1
    } }
    func db(_ k: Int) -> Double { 10 * log10(255 * 255 / (e[k] / n[k] + 1e-6)) }
    return (db(0), db(1))
}
let desc = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm, width: W, height: H, mipmapped: false)
desc.usage = [.renderTarget, .shaderRead]
desc.storageMode = .private
let out = pipeline.device.makeTexture(descriptor: desc)!

// The app skips pictures while the GPU is behind. Here every picture counts, so wait for each one.
var times: [Double] = []
func finish() {
    let start = CACurrentMediaTime()
    while !pipeline.isIdle() && CACurrentMediaTime() - start < 5 { usleep(1000) }
    if !pipeline.isIdle() { check(false, "GPU finished in time") }
    times.append(CACurrentMediaTime() - start)
}
for (speed, step) in [(12, 3), (60, 3), (12, 1), (12, 2)] {
    pipeline.reset()
    pipeline.useStep(step)
    for i in 0...10 {
        if i == 7 { pipeline.useStep(step == 3 ? 3 : 3 - step) }      // the size also changes on the way
        pipeline.submit(picture(i * speed), time: 100 + Double(i) / 60)
        finish()
    }
    check(pipeline.drawMiddle(into: out), "picture drawn")
    let q = quality(out, 10 * speed - speed / 2)
    print(String(format: "     speed %d size %d: world %.1f dB, fixed elements %.1f dB", speed, step, q.world, q.hud))
    check(q.world > 28 && q.hud > 28, "quality")
}

// The light goes up from picture to picture, like walking out of a cave
pipeline.reset()
pipeline.useStep(3)
for i in 0...4 {
    pipeline.submit(picture(i * 12, light: 0.5 + 0.08 * Float(i)), time: 200 + Double(i) / 60)
    finish()
}
check(pipeline.drawMiddle(into: out), "picture drawn")
let lit = quality(out, 42, light: 0.78)
print(String(format: "     changing light: world %.1f dB", lit.world))
check(lit.world > 30, "changing light")

// A new scene: nothing in between, the picture is one of the two
pipeline.submit(picture(0, other: true), time: 200 + 5.0 / 60)
finish()
check(pipeline.drawMiddle(into: out), "picture drawn")
let cut = quality(out, 0, other: true)
print(String(format: "     new scene: world %.1f dB", cut.world))
check(cut.world > 40, "new scene is not mixed with the old one")

// The Picture page
func numbers() -> (sum: UInt64, detail: Double, mean: Double) {
    let d = read(out)
    var sum: UInt64 = 0, detail = 0.0, mean = 0.0
    for y in 0..<H { for x in 1..<W {
        let i = (y * W + x) * 4
        sum = sum &* 31 &+ UInt64(d[i])
        detail += abs(Double(d[i]) - Double(d[i - 4]))
        mean += Double(d[i])
    } }
    return (sum, detail / Double(H * (W - 1)), mean / Double(H * (W - 1)))
}
func look(_ e: Enhancement) -> (sum: UInt64, detail: Double, mean: Double) {
    pipeline.setLook(e)
    check(pipeline.drawMiddle(into: out), "picture drawn")
    return numbers()
}
pipeline.reset()
pipeline.useStep(3)
for i in 0...4 {
    pipeline.submit(picture(i * 12, light: 0.6), time: 300 + Double(i) / 60)
    finish()
}
let plain = look(Enhancement()), sharp = look(Enhancement.sharp), dark = look(Enhancement.dark), again = look(Enhancement())
print(String(format: "     detail: plain %.2f, sharp %.2f; brightness: plain %.1f, dark scenes %.1f", plain.detail, sharp.detail, plain.mean, dark.mean))
check(sharp.detail > plain.detail * 1.05 && abs(sharp.mean - plain.mean) < 2, "sharpening shows more detail at the same brightness")
check(dark.mean > plain.mean + 5, "dark areas get lighter")
check(again.sum == plain.sum, "enhancement off: the picture is unchanged")

// Without frame generation the game's own picture is shown, from the first one on
pipeline.reset(generate: false)
pipeline.submit(picture(24), time: 400)
finish()
check(pipeline.hasPicture(), "first picture ready")

// A 40 FPS game leaves 25 ms for each picture. Test machines without a real graphics card can need more.
let typical = times.sorted()[times.count / 2]
let fastEnough = typical < 0.025
print(String(format: "     one picture takes %.1f ms", typical * 1000))

// The real overlay window with the real drawing thread, fed like a 40 FPS game that sometimes hitches
let frames = (0..<30).map { picture($0 * 12) }
MainActor.assumeIsolated {
    _ = NSApplication.shared
    let view = OverlayView(device: pipeline.device)
    let window = OverlayWindow(view: view)
    window.setFrame(NSRect(x: 0, y: 0, width: 640, height: 360), display: false)
    view.arrange(points: CGSize(width: 640, height: 360), scale: 2, pixels: CGSize(width: W, height: H))
    window.orderFrontRegardless()
    pipeline.reset()
    let r = Renderer(pipeline: pipeline, layer: view.metal, multiplier: 0) { t in
        view.displayLink(target: t, selector: #selector(Renderer.tick(_:)))
    }
    r.show(true)
    Thread.detachNewThread {
        for i in 0..<200 {
            pipeline.submit(frames[i % 30], time: CACurrentMediaTime())
            usleep(i % 40 == 39 ? 80000 : 25000)
        }
    }
    RunLoop.main.run(until: Date().addingTimeInterval(1))
    _ = pipeline.stats()
    let first = r.refreshes
    RunLoop.main.run(until: Date().addingTimeInterval(3))
    let s = pipeline.stats()
    print(String(format: "     refreshes/s %d, game %.0f FPS, on screen %.0f FPS, analysis height %d", (r.refreshes - first) / 3, s.gameFPS, s.outputFPS, s.analysisHeight))
    check(r.refreshes - first > 60, "drawing thread runs")
    if fastEnough || s.outputFPS > s.gameFPS * 1.2 {
        check(s.outputFPS > s.gameFPS * 1.2, "more pictures than the game")
    } else {
        print("skip  more pictures than the game: this machine is too slow for a 40 FPS game")
    }
    r.end()
    RunLoop.main.run(until: Date().addingTimeInterval(0.5))
    let after = r.refreshes
    RunLoop.main.run(until: Date().addingTimeInterval(0.5))
    check(r.refreshes == after, "drawing thread ends")
}

// Auto steps aside only when the game is as fast as the display, and comes back
var aside = Aside()
for i in 0..<10 { aside.update(auto: true, gameFPS: 60, displayFPS: 60, now: Double(i)) }
check(aside.active, "steps aside at display speed")
for i in 10..<14 { aside.update(auto: true, gameFPS: 40, displayFPS: 60, now: Double(i)) }
check(!aside.active, "comes back when the game slows down")
for i in 0..<10 { aside.update(auto: false, gameFPS: 60, displayFPS: 60, now: Double(i)) }
check(!aside.active, "never steps aside with a chosen multiplier")

// Updating: a local server plays GitHub, the DMG made just now plays the new version, a copy of the app the old one
let versions = [("4.36", "4.9", true), ("5", "4.36", true), ("4.36.1", "4.36", true), ("4.36", "4.36", false), ("4.9", "4.36", false), ("x", "4", false)]
check(versions.allSatisfy { Release.newer($0.0, than: $0.1) == $0.2 }, "version order")
check(Release.target(for: URL(fileURLWithPath: "/Volumes/FrameDuplicate/FrameDuplicate.app")).path == "/Applications/FrameDuplicate.app", "opened from the DMG")
if CommandLine.arguments.count > 4 {
    let server = CommandLine.arguments[2], app = URL(fileURLWithPath: CommandLine.arguments[3]), newest = CommandLine.arguments[4]
    func version() -> String? {
        NSDictionary(contentsOf: app.appendingPathComponent("Contents/Info.plist"))?["CFBundleShortVersionString"] as? String
    }
    final class Answer: @unchecked Sendable { var text = "no answer" }
    func update(_ name: String, from current: String) -> String {
        let answer = Answer(), done = DispatchSemaphore(value: 0)
        Task.detached {
            do {
                if let r = try await Release.find(api: URL(string: "\(server)/\(name)")!, current: current) {
                    let dmg = try await r.download()
                    defer { try? FileManager.default.removeItem(at: dmg) }
                    try r.install(dmg, over: app)
                    answer.text = "installed"
                } else {
                    answer.text = "none"
                }
            } catch {
                answer.text = "error: \((error as? PipelineError)?.text ?? error.localizedDescription)"
            }
            done.signal()
        }
        _ = done.wait(timeout: .now() + 60)
        return answer.text
    }
    for (name, current, wanted) in [("good", newest, "none"), ("damaged", "4.0", "error"), ("nodigest", "4.0", "error"),
                                    ("wrongversion", "4.0", "error"), ("missing", "4.0", "error"), ("good", "4.0", "installed")] {
        let result = update(name, from: current)
        check(result.hasPrefix(wanted), "update \(name) from \(current): \(result)")
        check(version() == (wanted == "installed" ? newest : "4.0"), "version in place: \(version() ?? "none")")
    }
    let left = try FileManager.default.contentsOfDirectory(atPath: app.deletingLastPathComponent().path)
    check(left == ["FrameDuplicate.app"], "nothing left behind: \(left)")
}
// Old versions: planted copies in a folder of their own
let garden = FileManager.default.temporaryDirectory.appendingPathComponent("old-versions-\(UUID().uuidString)")
func plant(_ name: String, _ id: String, _ version: String) throws -> URL {
    let app = garden.appendingPathComponent(name), contents = app.appendingPathComponent("Contents")
    try FileManager.default.createDirectory(at: contents, withIntermediateDirectories: true)
    let info: NSDictionary = ["CFBundleIdentifier": id, "CFBundleShortVersionString": version, "CFBundlePackageType": "APPL"]
    try info.write(to: contents.appendingPathComponent("Info.plist"))
    return app
}
let ours = "app.frameduplicate.mac"
let me = try plant("FrameDuplicate.app", ours, "4.36")
_ = try plant("FrameDuplicate 2.app", ours, "4.35")
_ = try plant("FrameDuplicate 3.app", ours, "99.0")
_ = try plant("FrameDuplicate 4.app", ours, "4.36")
_ = try plant("FrameBoost.app", "app.frameboost.mac", "4.34")
_ = try plant("FrameDuplicate Notes.app", "com.example.notes", "1.0")
try Data("no image".utf8).write(to: garden.appendingPathComponent("FrameDuplicate broken.dmg"))
var expected = ["FrameBoost.app", "FrameDuplicate 2.app"]
let dmg = URL(fileURLWithPath: "FrameDuplicate.dmg")
if FileManager.default.fileExists(atPath: dmg.path), CommandLine.arguments.count > 4 {
    try FileManager.default.copyItem(at: dmg, to: garden.appendingPathComponent("FrameDuplicate-Mac.dmg"))
    let before = OldVersions.search([garden], own: me, current: "4.36").map { $0.url.lastPathComponent }.sorted()
    check(before == expected, "a newer disk image is left alone: \(before)")
    expected.append("FrameDuplicate-Mac.dmg")
}
let current = CommandLine.arguments.count > 4 ? CommandLine.arguments[4] : "4.36"
// With the real version number the planted 4.36 counts as old too, but never the running copy
let old = OldVersions.search([garden], own: me, current: current).filter { $0.url.lastPathComponent != "FrameDuplicate 4.app" }
let names = old.map { $0.url.lastPathComponent }.sorted()
check(names == expected.sorted(), "old versions found: \(names)")
check(old.allSatisfy { $0.bytes > 0 }, "their sizes are known")
let moved = OldVersions.trash(old)
let left = OldVersions.search([garden], own: me, current: current).filter { $0.url.lastPathComponent != "FrameDuplicate 4.app" }
check(moved == old.count && left.isEmpty, "moved to the Trash: \(moved)")
check(FileManager.default.fileExists(atPath: me.path), "the running copy stays")
try? FileManager.default.removeItem(at: garden)

let oldSettings = UserDefaults(suiteName: "check.old")!, newSettings = UserDefaults(suiteName: "check.new")!
newSettings.removePersistentDomain(forName: "check.new")
oldSettings.set(4, forKey: "multiplier")
oldSettings.set("tr", forKey: "lang")
Upgrade.importSettings(from: oldSettings, to: newSettings)
check(newSettings.integer(forKey: "multiplier") == 4 && newSettings.string(forKey: "lang") == "tr", "settings of the old version taken over")
exit(failed ? 1 : 0)
