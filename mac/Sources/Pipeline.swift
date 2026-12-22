import CoreVideo
import Foundation
import Metal
import QuartzCore

// Same memory layout as the structs in Shaders.metal
struct LevelParams {
    var size = SIMD2<Int32>(0, 0)
    var grid = SIMD2<Int32>(0, 0)
    var coarseGrid = SIMD2<Int32>(1, 1)
    var radius: Int32 = 1
    var hasCoarse: Int32 = 0
    var lambda: Float = 0.0003
    var overlap: Int32 = 0
    var subpixel: Int32 = 0
    var prevSign: Float = 0
    var globalScale: Float = 0
}

struct WarpParams {
    var outSize = SIMD2<Float>(1, 1)
    var inSize = SIMD2<Float>(1, 1)
    var gridSize = SIMD2<Float>(1, 1)
    var scale: Float = 1
    var t: Float = 0
    var singleCost: Float = 1.3
    var cell: Float = 2
    var cameraScale: Float = 8
}

// Same memory layout as EnhanceParams in Shaders.metal, each 0...1
struct EnhanceParams {
    var sharpness: Float = 0
    var vibrance: Float = 0
    var contrast: Float = 0
    var shadows: Float = 0
}

/// The Picture page, each value 0...100
struct Enhancement: Equatable, Sendable {
    var sharpness = 0
    var vibrance = 0
    var contrast = 0
    var shadows = 0

    static let sharp = Enhancement(sharpness: 60, vibrance: 0, contrast: 0, shadows: 0)
    static let vivid = Enhancement(sharpness: 40, vibrance: 45, contrast: 20, shadows: 0)
    static let dark = Enhancement(sharpness: 30, vibrance: 0, contrast: 0, shadows: 60)

    var active: Bool { sharpness > 0 || vibrance > 0 || contrast > 0 || shadows > 0 }
    var params: EnhanceParams {
        func part(_ v: Int) -> Float { Float(min(max(v, 0), 100)) / 100 }
        return EnhanceParams(sharpness: part(sharpness), vibrance: part(vibrance), contrast: part(contrast), shadows: part(shadows))
    }
}

struct PipelineError: Error { let text: String }

/// Reuses textures and buffers. Making new ones in the middle of a game costs time and causes hitches.
final class Pool {
    private struct Key: Hashable { let format: UInt, w: Int, h: Int }
    private let device: MTLDevice
    private let lock = NSLock()
    private var free: [Key: [MTLTexture]] = [:]
    private var buffers: [MTLBuffer] = []
    private var epoch = 0
    init(device: MTLDevice) { self.device = device }

    var current: Int {
        lock.lock()
        defer { lock.unlock() }
        return epoch
    }

    /// Sizes changed: forget everything, also what is still in use
    func clear() {
        lock.lock()
        defer { lock.unlock() }
        epoch += 1
        free.removeAll()
    }

    func texture(_ format: MTLPixelFormat, _ w: Int, _ h: Int) -> MTLTexture? {
        lock.lock()
        let found = free[Key(format: format.rawValue, w: max(w, 1), h: max(h, 1))]?.popLast()
        lock.unlock()
        if let t = found { return t }
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: format, width: max(w, 1), height: max(h, 1), mipmapped: false)
        // bgra8: game pictures, rgba8: the finished picture on its way to the enhancement pass
        d.usage = format == .bgra8Unorm ? [.shaderRead] : (format == .rgba8Unorm ? [.shaderRead, .renderTarget] : [.shaderRead, .shaderWrite])
        d.storageMode = .private
        return device.makeTexture(descriptor: d)
    }

    func buffer() -> MTLBuffer? {
        lock.lock()
        let found = buffers.popLast()
        lock.unlock()
        return found ?? device.makeBuffer(length: 32, options: .storageModePrivate)
    }

    func give(_ textures: [MTLTexture], _ made: Int) {
        lock.lock()
        defer { lock.unlock() }
        guard made == epoch else { return }
        for t in textures { free[Key(format: t.pixelFormat.rawValue, w: t.width, h: t.height), default: []].append(t) }
    }

    func give(_ b: MTLBuffer) {
        lock.lock()
        defer { lock.unlock() }
        buffers.append(b)
    }
}

/// Everything that depends on the picture size
final class Sizes {
    let outWidth: Int
    let outHeight: Int
    let levels: [(w: Int, h: Int)]
    let scale: Float
    init(outWidth: Int, outHeight: Int, analysisHeight: Int) {
        self.outWidth = outWidth
        self.outHeight = outHeight
        let ih = min(outHeight, analysisHeight)
        scale = Float(outHeight) / Float(ih)
        var l = [(w: max(1, Int((Float(outWidth) / scale).rounded())), h: ih)]
        while l.count < 7, (min(l.last!.w, l.last!.h) + 1) / 2 >= 32 {
            l.append((w: (l.last!.w + 1) / 2, h: (l.last!.h + 1) / 2))
        }
        levels = l
    }
}

/// Our own copy of one captured picture. The system gets its buffer back at once: holding on to several
/// of them makes the capture skip pictures.
final class Frame {
    let texture: MTLTexture
    let time: Double
    private(set) var pyramid: [MTLTexture]
    private let pool: Pool
    private let epoch: Int
    init(texture: MTLTexture, time: Double, pyramid: [MTLTexture], pool: Pool, epoch: Int) {
        self.texture = texture
        self.time = time
        self.pyramid = pyramid
        self.pool = pool
        self.epoch = epoch
    }
    deinit { pool.give([texture] + pyramid, epoch) }
}

/// Motion data between two neighbouring pictures
final class Pair {
    let id: Int
    let a: Frame
    let b: Frame
    let hold: Bool          // the pause between them is too long to fill
    let sizes: Sizes
    let lumaA: MTLTexture
    let ab: [MTLTexture]
    let ba: [MTLTexture]
    let rough: MTLTexture
    let vectors: MTLTexture
    let pin: MTLTexture
    let stats: MTLBuffer    // 0..15 picture statistics, 16..19 camera shift
    private let pool: Pool
    private let epoch: Int
    init(id: Int, a: Frame, b: Frame, hold: Bool, sizes: Sizes, lumaA: MTLTexture, ab: [MTLTexture], ba: [MTLTexture],
         rough: MTLTexture, vectors: MTLTexture, pin: MTLTexture, stats: MTLBuffer, pool: Pool, epoch: Int) {
        self.id = id
        self.a = a
        self.b = b
        self.hold = hold
        self.sizes = sizes
        self.lumaA = lumaA
        self.ab = ab
        self.ba = ba
        self.rough = rough
        self.vectors = vectors
        self.pin = pin
        self.stats = stats
        self.pool = pool
        self.epoch = epoch
    }
    deinit {
        pool.give(ab + ba + [rough, vectors, pin], epoch)
        pool.give(stats)
    }
}

/// Decides which moment of the game each display refresh shows.
/// We stay just far enough behind the game that the next picture is nearly always ready in time, judged by the
/// slower pictures of the last second, not by the average. After a hitch the picture does not jump to the present:
/// it carries on from where it was and catches up a little faster than normal.
struct Pacer {
    private var needs: [Double] = []
    private var delay = 0.03
    private var head: Double?
    private var last = 0.0

    /// `need`: from the time of the older picture until the pair was ready
    mutating func arrived(need: Double) {
        needs.append(need)
        if needs.count > 48 { needs.removeFirst() }
        let x = needs.sorted()
        delay = min(min(x[Int(0.92 * Double(x.count - 1))], x[x.count / 2] * 1.6) + 0.001, 0.25)
    }

    mutating func advance(target: Double, refresh: Double, newest: Double) -> Double {
        let goal = target - delay - refresh
        let step = min(max(target - last, 0), 0.1)
        last = target
        var h = goal
        if let old = head, abs(goal - old) < 0.25 + step {
            let error = goal - (old + step)
            h = old + step * (1 + min(max(error * 6, -0.15), 0.6))
        }
        h = min(h, newest)
        head = h
        return h
    }
}

struct PipelineStats {
    var gameFPS = 0.0
    var outputFPS = 0.0
    var analysisHeight = 0
}

/// Capture thread: submit(). Drawing thread: render(). Main thread: the rest. GPU callback thread: finished().
/// `lock` protects everything below it. It is never held while waiting for the display or the GPU.
final class Pipeline {
    let device: MTLDevice
    private let queue: MTLCommandQueue
    private let cache: CVMetalTextureCache
    private var kernels: [String: MTLComputePipelineState] = [:]
    private let warp: MTLRenderPipelineState
    private let warpBetween: MTLRenderPipelineState     // the same into an rgba8 texture
    private let enhance: MTLRenderPipelineState
    private let pool: Pool
    private let dummy: MTLTexture
    private let dummyPin: MTLTexture

    private static let heights = [360, 432, 540, 720]

    private let lock = NSLock()
    private var profile = GameProfile()
    private var look = Enhancement()
    private var generating = true        // false: only the enhancement, each game picture is shown once
    private var sizes: Sizes?
    private var step = 3                 // index into `heights`
    private var score: MTLTexture?       // what we know about fixed screen elements
    private var lastFrame: Frame?
    private var lastPair: Pair?          // newest submitted (for motion continuity)
    private var pairs: [Pair] = []       // finished by the GPU, oldest first
    private var nextId = 1
    private var generation = 0
    private var pending: [Double] = []   // submission times of unfinished work
    private var interval = 1.0 / 60.0    // smoothed time between game frames
    private var pacer = Pacer()
    private var gpuCost = 0.0
    private var slowCount = 0
    private var easyCount = 0
    private var easyNeeded = 600         // grows each time a larger size turned out too heavy
    private var shown: (id: Int, t: Float) = (0, -1)
    private var inFlight = 0
    private var captured = 0
    private var presented = 0
    private var statsTime = CACurrentMediaTime()
    private var flushCount = 0

    init(shaderSource: String, pixelFormat: MTLPixelFormat) throws {
        guard let device = MTLCreateSystemDefaultDevice(), let queue = device.makeCommandQueue() else {
            throw PipelineError(text: "Metal is not available on this Mac.")
        }
        self.device = device
        self.queue = queue
        pool = Pool(device: device)
        var made: CVMetalTextureCache?
        CVMetalTextureCacheCreate(kCFAllocatorDefault, nil, device, nil, &made)
        guard let cache = made else { throw PipelineError(text: "Could not create the texture cache.") }
        self.cache = cache

        let library = try device.makeLibrary(source: shaderSource, options: nil)
        for name in ["lumaCS", "downCS", "globalCS", "flowCS", "statsCS", "hudCS", "pinCS", "rescaleCS", "selectCS", "medianCS"] {
            guard let f = library.makeFunction(name: name) else { throw PipelineError(text: "Missing GPU function \(name).") }
            kernels[name] = try device.makeComputePipelineState(function: f)
        }
        let d = MTLRenderPipelineDescriptor()
        d.vertexFunction = library.makeFunction(name: "fullVS")
        d.fragmentFunction = library.makeFunction(name: "warpFS")
        d.colorAttachments[0].pixelFormat = pixelFormat
        warp = try device.makeRenderPipelineState(descriptor: d)
        d.colorAttachments[0].pixelFormat = .rgba8Unorm
        warpBetween = try device.makeRenderPipelineState(descriptor: d)
        d.fragmentFunction = library.makeFunction(name: "enhanceFS")
        d.colorAttachments[0].pixelFormat = pixelFormat
        enhance = try device.makeRenderPipelineState(descriptor: d)

        guard let dummy = pool.texture(.rgba16Float, 1, 1), let dummyPin = pool.texture(.r8Uint, 1, 1) else {
            throw PipelineError(text: "Not enough graphics memory.")
        }
        self.dummy = dummy
        self.dummyPin = dummyPin
        // New textures hold undefined values: set these two to zero
        if let zero = device.makeBuffer(length: 256, options: .storageModeShared), let cb = queue.makeCommandBuffer(),
           let blit = cb.makeBlitCommandEncoder() {
            memset(zero.contents(), 0, 256)
            for t in [dummy, dummyPin] {
                blit.copy(from: zero, sourceOffset: 0, sourceBytesPerRow: 256, sourceBytesPerImage: 256,
                          sourceSize: MTLSize(width: 1, height: 1, depth: 1), to: t, destinationSlice: 0, destinationLevel: 0,
                          destinationOrigin: MTLOrigin(x: 0, y: 0, z: 0))
            }
            blit.endEncoding()
            cb.commit()
        }
    }

    private func grid(_ l: (w: Int, h: Int)) -> (w: Int, h: Int) { ((l.w + 7) / 8, (l.h + 7) / 8) }

    private func makePair(_ s: Sizes, a: Frame, b: Frame, lumaA: MTLTexture, hold: Bool) -> Pair? {
        let epoch = pool.current
        let ab = s.levels.compactMap { l in pool.texture(.rgba16Float, grid(l).w, grid(l).h) }
        let ba = s.levels.compactMap { l in pool.texture(.rgba16Float, grid(l).w, grid(l).h) }
        let cw = (s.levels[0].w + 1) / 2, ch = (s.levels[0].h + 1) / 2
        guard ab.count == s.levels.count, ba.count == s.levels.count,
              let rough = pool.texture(.rgba16Float, cw, ch), let vectors = pool.texture(.rgba16Float, cw, ch),
              let pin = pool.texture(.r8Uint, s.levels[0].w, s.levels[0].h), let stats = pool.buffer() else { return nil }
        nextId += 1
        return Pair(id: nextId, a: a, b: b, hold: hold, sizes: s, lumaA: lumaA, ab: ab, ba: ba, rough: rough, vectors: vectors,
                    pin: pin, stats: stats, pool: pool, epoch: epoch)
    }

    /// Forget all pictures (new window or new size). Call with the lock held.
    private func resetHistory() {
        generation += 1
        pool.clear()
        sizes = nil
        score = nil
        lastFrame = nil
        lastPair = nil
        pairs.removeAll()
        pending.removeAll()
        pacer = Pacer()
        shown = (0, -1)
    }

    /// The Picture page. The next refresh shows it, also when the game stands still.
    func setLook(_ new: Enhancement) {
        lock.lock()
        defer { lock.unlock() }
        guard new != look else { return }
        look = new
        shown = (0, -1)
    }

    func reset(profile: GameProfile = GameProfile(), generate: Bool = true) {
        lock.lock()
        defer { lock.unlock() }
        resetHistory()
        self.profile = profile
        generating = generate
        step = Pipeline.heights.count - 1
        interval = 1.0 / 60.0
        gpuCost = 0
        slowCount = 0
        easyCount = 0
        easyNeeded = 600
        captured = 0
        presented = 0
        statsTime = CACurrentMediaTime()
    }

    // MARK: analysis (capture thread)

    func submit(_ buffer: CVPixelBuffer, time: Double) {
        let w = CVPixelBufferGetWidth(buffer), h = CVPixelBufferGetHeight(buffer)
        var made: CVMetalTexture?
        CVMetalTextureCacheCreateTextureFromImage(kCFAllocatorDefault, cache, buffer, nil, .bgra8Unorm, w, h, 0, &made)
        guard let owner = made, let source = CVMetalTextureGetTexture(owner) else { return }

        lock.lock()
        defer { lock.unlock() }
        captured += 1
        flushCount += 1
        if flushCount % 120 == 0 { CVMetalTextureCacheFlush(cache, 0) }
        // The GPU is behind: skip this picture instead of letting work pile up
        if pending.count >= 2 { return }
        if let s = sizes, s.outWidth != w || s.outHeight != h { resetHistory() }
        let before = sizes
        if sizes == nil { sizes = Sizes(outWidth: w, outHeight: h, analysisHeight: Pipeline.heights[step]) }
        guard let s = sizes, let cb = queue.makeCommandBuffer(), let texture = pool.texture(.bgra8Unorm, w, h),
              let pyramid = makePyramid(s) else { return }
        if let blit = cb.makeBlitCommandEncoder() {
            blit.copy(from: source, sourceSlice: 0, sourceLevel: 0, sourceOrigin: MTLOrigin(x: 0, y: 0, z: 0),
                      sourceSize: MTLSize(width: w, height: h, depth: 1),
                      to: texture, destinationSlice: 0, destinationLevel: 0, destinationOrigin: MTLOrigin(x: 0, y: 0, z: 0))
            blit.endEncoding()
        }
        let frame = Frame(texture: texture, time: time, pyramid: pyramid, pool: pool, epoch: pool.current)
        if generating { fillPyramid(cb, s, texture, pyramid) }

        var pair: Pair?
        if !generating || lastFrame == nil {
            // Shown as it is: nothing to calculate
            pair = makePair(s, a: frame, b: frame, lumaA: pyramid[0], hold: true)
        } else if let a = lastFrame, a.time < time {
            let dt = time - a.time
            // After a change of the analysis size the older picture has the wrong pyramid: make it again
            var older: Frame? = a
            if before !== s || a.pyramid[0].height != s.levels[0].h || a.pyramid[0].width != s.levels[0].w {
                older = nil
                if let again = makePyramid(s) {
                    fillPyramid(cb, s, a.texture, again)
                    older = Frame(texture: a.texture, time: a.time, pyramid: again, pool: pool, epoch: -1)
                }
            }
            if let o = older, let p = makePair(s, a: a, b: frame, lumaA: o.pyramid[0], hold: dt > 0.25) {
                if dt <= 0.25 { interval += (dt - interval) * 0.12 }
                analyse(cb, p, from: o.pyramid, previous: lastPair)
                pair = p
                lastPair = p
            }
        }
        lastFrame = frame
        pending.append(CACurrentMediaTime())
        let gen = generation, result = pair
        cb.addCompletedHandler { [weak self] done in
            withExtendedLifetime((owner, buffer)) {}      // the system may have its picture back now
            self?.finished(result, generation: gen, gpuSeconds: done.gpuEndTime - done.gpuStartTime)
        }
        cb.commit()
    }

    private func makePyramid(_ s: Sizes) -> [MTLTexture]? {
        let p = s.levels.compactMap { pool.texture(.r16Float, $0.w, $0.h) }
        return p.count == s.levels.count ? p : nil
    }

    private func fillPyramid(_ cb: MTLCommandBuffer, _ s: Sizes, _ texture: MTLTexture, _ p: [MTLTexture]) {
        run(cb, "lumaCS", [texture, p[0]], s.levels[0])
        for i in p.indices.dropFirst() { run(cb, "downCS", [p[i - 1], p[i]], s.levels[i]) }
    }

    private func finished(_ pair: Pair?, generation gen: Int, gpuSeconds: Double) {
        lock.lock()
        defer { lock.unlock() }
        guard gen == generation else { return }
        if !pending.isEmpty { pending.removeFirst() }
        guard let pair = pair else { return }
        pairs.append(pair)
        if pairs.count > 8 { pairs.removeFirst() }
        if !pair.hold { pacer.arrived(need: min(max(CACurrentMediaTime() - pair.a.time, 0), 0.25)) }
        manage(gpuSeconds)
    }

    /// Too heavy for this Mac while the game runs: analyse a smaller picture. Room to spare: go back up.
    private func manage(_ gpuSeconds: Double) {
        gpuCost += (gpuSeconds - gpuCost) * 0.1
        slowCount = gpuCost > interval * 0.4 ? slowCount + 1 : 0
        let next = min(step + 1, Pipeline.heights.count - 1)
        let growth = pow(Double(Pipeline.heights[next]) / Double(Pipeline.heights[step]), 2)
        easyCount = next > step && gpuCost * growth < interval * 0.25 ? easyCount + 1 : 0
        if slowCount > 40, step > 0 {
            step -= 1
            easyNeeded = min(easyNeeded * 2, 20000)
        } else if easyCount > easyNeeded {
            step = next
        } else {
            return
        }
        slowCount = 0
        easyCount = 0
        gpuCost = 0
        if let s = sizes { sizes = Sizes(outWidth: s.outWidth, outHeight: s.outHeight, analysisHeight: Pipeline.heights[step]) }
    }

    /// For the automatic check: 0 = smallest analysis picture
    func useStep(_ n: Int) {
        lock.lock()
        defer { lock.unlock() }
        step = min(max(n, 0), Pipeline.heights.count - 1)
        if let s = sizes { sizes = Sizes(outWidth: s.outWidth, outHeight: s.outHeight, analysisHeight: Pipeline.heights[step]) }
    }

    private func run(_ cb: MTLCommandBuffer, _ name: String, _ textures: [MTLTexture], _ size: (w: Int, h: Int),
                     _ setup: ((MTLComputeCommandEncoder) -> Void)? = nil) {
        guard let k = kernels[name], let e = cb.makeComputeCommandEncoder() else { return }
        e.setComputePipelineState(k)
        for (i, t) in textures.enumerated() { e.setTexture(t, index: i) }
        setup?(e)
        e.dispatchThreads(MTLSize(width: size.w, height: size.h, depth: 1),
                          threadsPerThreadgroup: MTLSize(width: 8, height: 8, depth: 1))
        e.endEncoding()
    }

    private func analyse(_ cb: MTLCommandBuffer, _ p: Pair, from a: [MTLTexture], previous: Pair?) {
        let s = p.sizes, b = p.b.pyramid, n = s.levels.count
        let before = previous.flatMap { $0.b === p.a && !$0.hold && $0.sizes === s ? $0 : nil }
        let stats = p.stats

        if let blit = cb.makeBlitCommandEncoder() {
            blit.fill(buffer: stats, range: 0..<16, value: 0)
            blit.fill(buffer: stats, range: 16..<20, value: 255)
            blit.endEncoding()
        }
        // Movement of the whole picture, on a level about an eighth of the size
        let g = min(3, n - 1)
        run(cb, "globalCS", [a[g], b[g]], (w: 97, h: 49)) { $0.setBuffer(stats, offset: 16, index: 0) }

        for (from, to, flow, sign) in [(a, b, p.ab, Float(1)), (b, a, p.ba, Float(-1))] {
            for i in stride(from: n - 1, through: 0, by: -1) {
                let size = grid(s.levels[i])
                let coarse = i < n - 1
                var L = LevelParams()
                L.size = SIMD2(Int32(s.levels[i].w), Int32(s.levels[i].h))
                L.grid = SIMD2(Int32(size.w), Int32(size.h))
                if coarse {
                    let c = grid(s.levels[i + 1])
                    L.coarseGrid = SIMD2(Int32(c.w), Int32(c.h))
                }
                L.radius = coarse ? (i == 0 ? 1 : 2) : 6
                L.hasCoarse = coarse ? 1 : 0
                L.overlap = i > 0 ? 4 : 0
                L.subpixel = i == 0 ? 1 : 0
                L.prevSign = before == nil ? 0 : sign
                L.globalScale = sign * Float(1 << g) / Float(1 << i)
                run(cb, "flowCS", [from[i], to[i], coarse ? flow[i + 1] : dummy, before?.ab[i] ?? dummy, flow[i]], size) { e in
                    e.setBytes(&L, length: MemoryLayout<LevelParams>.stride, index: 0)
                    e.setBuffer(stats, offset: 16, index: 1)
                }
            }
        }
        run(cb, "statsCS", [p.ab[0], a[0], b[0]], grid(s.levels[0])) { $0.setBuffer(stats, offset: 0, index: 0) }

        // Fixed screen elements
        let full = s.levels[0]
        var H = profile.hud
        if score == nil, let zero = pool.texture(.r32Uint, full.w, full.h) {
            run(cb, "rescaleCS", [dummyPin, zero], full)   // a 1x1 texture that holds zero
            score = zero
        }
        if let old = score, old.width != full.w || old.height != full.h, let scaled = pool.texture(.r32Uint, full.w, full.h) {
            run(cb, "rescaleCS", [old, scaled], full)
            score = scaled
        }
        if let old = score, let new = pool.texture(.r32Uint, full.w, full.h) {
            run(cb, "hudCS", [p.a.texture, p.b.texture, a[0], b[0], old, new], full) { e in
                e.setBuffer(stats, offset: 0, index: 0)
                e.setBytes(&H, length: MemoryLayout<HudParams>.stride, index: 1)
            }
            pool.give([old], pool.current)
            score = new
            run(cb, "pinCS", [new, before?.pin ?? dummyPin, p.pin], full) { e in
                e.setBytes(&H, length: MemoryLayout<HudParams>.stride, index: 0)
            }
        }

        var W = params(s)
        let cells = (w: p.vectors.width, h: p.vectors.height)
        run(cb, "selectCS", [a[0], b[0], p.ab[0], p.ba[0], p.pin, p.rough], cells) { e in
            e.setBytes(&W, length: MemoryLayout<WarpParams>.stride, index: 0)
            e.setBuffer(stats, offset: 16, index: 1)
        }
        run(cb, "medianCS", [a[0], b[0], p.rough, p.vectors], cells) { e in
            e.setBytes(&W, length: MemoryLayout<WarpParams>.stride, index: 0)
        }
    }

    private func params(_ s: Sizes) -> WarpParams {
        let g = grid(s.levels[0])
        var W = WarpParams()
        W.outSize = SIMD2(Float(s.outWidth), Float(s.outHeight))
        W.inSize = SIMD2(Float(s.levels[0].w), Float(s.levels[0].h))
        W.gridSize = SIMD2(Float(g.w), Float(g.h))
        W.scale = s.scale
        W.singleCost = profile.singleCost
        W.cameraScale = Float(1 << min(3, s.levels.count - 1))
        return W
    }

    // MARK: drawing (display refresh)

    /// Which picture belongs to the refresh at `target`. nil when there is nothing new to show.
    private func choose(target: Double, refresh: Double, multiplier: Int, skip: Bool) -> (pair: Pair, W: WarpParams, look: Enhancement)? {
        lock.lock()
        defer { lock.unlock() }
        guard let newest = pairs.last else { return nil }
        if !generating {
            if inFlight >= 2 || shown.id == newest.id { return nil }
            pairs = [newest]
            inFlight += 1
            shown = (newest.id, 1)
            var W = params(newest.sizes)
            W.t = 1
            return (newest, W, look)
        }
        // Half rate: every second refresh. Not when the game itself is faster than that.
        if skip && multiplier == 0 && interval > 2 * refresh { return nil }
        let c = pacer.advance(target: target, refresh: refresh, newest: newest.b.time)
        while pairs.count > 1, pairs[0].b.time <= c { pairs.removeFirst() }

        let pair = pairs[0]
        var t: Float = 1
        if c < pair.b.time {
            var phase = min(max((c - pair.a.time) / (pair.b.time - pair.a.time), 0), 1)
            if pair.hold {
                phase = 0
            } else if multiplier > 0 {
                phase = (phase * Double(multiplier) + 0.001).rounded(.down) / Double(multiplier)
            }
            t = Float(phase)
        }
        if inFlight >= 2 || (shown.id == pair.id && abs(shown.t - t) < 0.002) { return nil }
        inFlight += 1
        shown = (pair.id, t)
        var W = params(pair.sizes)
        W.t = t
        return (pair, W, look)
    }

    private func drawn(_ ok: Bool) {
        lock.lock()
        inFlight -= 1
        if ok { presented += 1 } else { shown = (0, -1) }
        lock.unlock()
    }

    private func encode(_ cb: MTLCommandBuffer, _ pair: Pair, _ params: WarpParams, _ look: Enhancement, into out: MTLTexture) -> Bool {
        guard look.active else { return encodeWarp(cb, pair, params, into: out, state: warp) }
        let pool = self.pool, epoch = pool.current
        guard let between = pool.texture(.rgba8Unorm, out.width, out.height),
              encodeWarp(cb, pair, params, into: between, state: warpBetween) else { return false }
        let pass = MTLRenderPassDescriptor()
        pass.colorAttachments[0].texture = out
        pass.colorAttachments[0].loadAction = .dontCare
        pass.colorAttachments[0].storeAction = .store
        guard let e = cb.makeRenderCommandEncoder(descriptor: pass) else { return false }
        var E = look.params
        e.setRenderPipelineState(enhance)
        e.setFragmentTexture(between, index: 0)
        e.setFragmentBytes(&E, length: MemoryLayout<EnhanceParams>.stride, index: 0)
        e.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
        e.endEncoding()
        cb.addCompletedHandler { _ in pool.give([between], epoch) }
        return true
    }

    private func encodeWarp(_ cb: MTLCommandBuffer, _ pair: Pair, _ params: WarpParams, into out: MTLTexture,
                            state: MTLRenderPipelineState) -> Bool {
        var W = params
        let pass = MTLRenderPassDescriptor()
        pass.colorAttachments[0].texture = out
        pass.colorAttachments[0].loadAction = .dontCare
        pass.colorAttachments[0].storeAction = .store
        guard let e = cb.makeRenderCommandEncoder(descriptor: pass) else { return false }
        W.outSize = SIMD2(Float(out.width), Float(out.height))
        W.scale = W.outSize.y / W.inSize.y
        e.setRenderPipelineState(state)
        let textures = [pair.a.texture, pair.b.texture, pair.vectors, pair.pin, pair.lumaA]
        for (i, x) in textures.enumerated() { e.setFragmentTexture(x, index: i) }
        e.setFragmentBytes(&W, length: MemoryLayout<WarpParams>.stride, index: 0)
        e.setFragmentBuffer(pair.stats, offset: 0, index: 1)
        e.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
        e.endEncoding()
        return true
    }

    /// For the automatic check: the picture halfway between the two newest ones, drawn into `out`
    func drawMiddle(into out: MTLTexture) -> Bool {
        lock.lock()
        let newest = pairs.last
        var W = newest.map { params($0.sizes) } ?? WarpParams()
        let look = self.look
        lock.unlock()
        W.t = 0.5
        guard let pair = newest, let cb = queue.makeCommandBuffer(), encode(cb, pair, W, look, into: out) else { return false }
        cb.commit()
        cb.waitUntilCompleted()
        return cb.status == .completed
    }

    /// `multiplier` 0 = one picture per refresh (Auto). `skip`: this refresh is left out at half rate. Returns false when there is nothing new to show.
    @discardableResult
    func render(to layer: CAMetalLayer, target: Double, refresh: Double, multiplier: Int, skip: Bool = false) -> Bool {
        guard let (pair, params, look) = choose(target: target, refresh: refresh, multiplier: multiplier, skip: skip) else { return false }
        guard let drawable = layer.nextDrawable(), let cb = queue.makeCommandBuffer() else {
            drawn(false)
            return false
        }
        guard encode(cb, pair, params, look, into: drawable.texture) else {
            drawn(false)
            return false
        }
        cb.present(drawable)
        cb.addCompletedHandler { [weak self] _ in
            withExtendedLifetime(pair) {}      // its textures must not be reused before the GPU has read them
            self?.drawn(true)
        }
        cb.commit()
        return true
    }

    /// Rates since the last call
    func stats() -> PipelineStats {
        lock.lock()
        defer { lock.unlock() }
        let now = CACurrentMediaTime()
        let dt = max(now - statsTime, 0.001)
        let r = PipelineStats(gameFPS: Double(captured) / dt, outputFPS: Double(presented) / dt, analysisHeight: Pipeline.heights[step])
        captured = 0
        presented = 0
        statsTime = now
        return r
    }

    /// True while the GPU has been stuck on our work: show the game itself meanwhile
    func isStalled() -> Bool {
        lock.lock()
        defer { lock.unlock() }
        guard let first = pending.first else { return false }
        return CACurrentMediaTime() - first > 0.5
    }

    /// For the automatic check: true when the GPU has finished everything handed to it
    func isIdle() -> Bool {
        lock.lock()
        defer { lock.unlock() }
        return pending.isEmpty
    }

    func hasPicture() -> Bool {
        lock.lock()
        defer { lock.unlock() }
        return !pairs.isEmpty
    }
}
