import AppKit
import SwiftUI
import ScreenCaptureKit
import Carbon.HIToolbox

enum Lang: String { case en, tr }

struct Phrase {
    let en: String, tr: String
    func callAsFunction(_ l: Lang) -> String { l == .tr ? tr : en }
}

enum S {
    static let title = Phrase(en: "Frame Generation", tr: "Kare Üretimi")
    static let sub = Phrase(en: "Make any game or window look smoother.", tr: "Her oyunu ve pencereyi daha akıcı göster.")
    static let choose = Phrase(en: "Choose a window", tr: "Pencere seç")
    static let none = Phrase(en: "No open windows found. Start your game, then refresh.", tr: "Açık pencere bulunamadı. Oyununu aç, sonra yenile.")
    static let mult = Phrase(en: "Multiplier", tr: "Çarpan")
    static let auto = Phrase(en: "Auto", tr: "Otomatik")
    static let autoHint = Phrase(en: "One picture for every refresh of your display.", tr: "Ekranının her yenilemesine bir kare.")
    static let fixedHint = Phrase(en: "Times the game's FPS, up to your display's refresh rate.", tr: "Oyunun FPS'inin katı, en fazla ekranının Hz değeri kadar.")
    static let start = Phrase(en: "Start", tr: "Başlat")
    static let stop = Phrase(en: "Stop", tr: "Durdur")
    static let stats = Phrase(en: "Show FPS in the game", tr: "Oyunda FPS göster")
    static let keys = Phrase(en: "⌃⌥F starts and stops for the window in front. ⌃⌥O shows or hides FPS.", tr: "⌃⌥F öndeki pencere için başlatır ve durdurur. ⌃⌥O FPS'i açar ve kapatır.")
    static let perm = Phrase(en: "FrameDuplicate needs the Screen Recording permission to see the game. Allow it in System Settings, then quit and open FrameDuplicate again.",
                             tr: "FrameDuplicate'in oyunu görebilmesi için Ekran Kaydı izni gerekiyor. Sistem Ayarları'nda izin ver, sonra FrameDuplicate'i kapatıp yeniden aç.")
    static let permBtn = Phrase(en: "Open System Settings", tr: "Sistem Ayarları'nı Aç")
    static let off = Phrase(en: "Off", tr: "Kapalı")
    static let offHint = Phrase(en: "No extra pictures. Only the Picture page works.", tr: "Ara kare yok. Yalnızca Görüntü sayfası çalışır.")
    static let half = Phrase(en: "Half rate: less GPU work", tr: "Yarı hız: ekran kartına daha az yük")
    static let pageFrames = Phrase(en: "Frame Generation", tr: "Kare Üretimi")
    static let pagePicture = Phrase(en: "Picture", tr: "Görüntü")
    static let picTitle = Phrase(en: "Picture Enhancement", tr: "Görüntü İyileştirme")
    static let picSub = Phrase(en: "Sharper and clearer, in every game.", tr: "Her oyunda daha net ve canlı.")
    static let picSharp = Phrase(en: "Sharp", tr: "Net")
    static let picVivid = Phrase(en: "Vivid", tr: "Canlı")
    static let picDark = Phrase(en: "Dark scenes", tr: "Karanlık sahne")
    static let picCustom = Phrase(en: "Custom", tr: "Özel")
    static let sharpness = Phrase(en: "Sharpening", tr: "Netleştirme")
    static let vibrance = Phrase(en: "Vibrance", tr: "Canlılık")
    static let contrast = Phrase(en: "Contrast", tr: "Kontrast")
    static let shadows = Phrase(en: "Brighten dark areas", tr: "Karanlığı aydınlat")
    static let pickFirst = Phrase(en: "Choose a window on the Frame Generation page first.", tr: "Önce Kare Üretimi sayfasında bir pencere seç.")
    static let oldFind = Phrase(en: "Look for old versions", tr: "Eski sürümleri ara")
    static let oldLooking = Phrase(en: "Looking…", tr: "Aranıyor…")
    static let oldNone = Phrase(en: "No old versions found.", tr: "Eski sürüm bulunamadı.")
    static let oldTitle = Phrase(en: "Old versions on this Mac", tr: "Bu Mac'te eski sürümler var")
    static let oldButton = Phrase(en: "Move to Trash", tr: "Çöp Sepeti'ne taşı")
    static let oldMoved = Phrase(en: "Moved to the Trash: %d", tr: "Çöp Sepeti'ne taşındı: %d")
    static let oldPartly = Phrase(en: "Moved to the Trash: %d. Not possible: %d, drag them there in Finder.",
                                  tr: "Çöp Sepeti'ne taşındı: %d. Taşınamadı: %d, onları Finder'da kendin sürükle.")
    static let game = Phrase(en: "Game", tr: "Oyun")
    static let out = Phrase(en: "On screen", tr: "Ekranda")
    static let aside = Phrase(en: "The game already runs at your display's speed. FrameDuplicate stepped aside and comes back when the FPS drops.",
                              tr: "Oyun zaten ekranının hızında çalışıyor. FrameDuplicate kenara çekildi, FPS düşünce kendiliğinden geri gelir.")
    static let show = Phrase(en: "Show FrameDuplicate", tr: "FrameDuplicate'i Göster")
    static let updTitle = Phrase(en: "Version %@ is ready", tr: "%@ sürümü hazır")
    static let updBody = Phrase(en: "FrameDuplicate downloads it, closes and opens again. Your settings stay. macOS then asks for the Screen Recording permission again.",
                                tr: "FrameDuplicate onu indirir, kapanır ve yeniden açılır. Ayarların kalır. Mac sonra Ekran Kaydı iznini yeniden sorar.")
    static let updButton = Phrase(en: "Update now", tr: "Şimdi güncelle")
    static let updLoading = Phrase(en: "Updating…", tr: "Güncelleniyor…")
    static let updCheck = Phrase(en: "Check for updates", tr: "Güncellemeleri denetle")
    static let updChecking = Phrase(en: "Checking…", tr: "Denetleniyor…")
    static let updCurrent = Phrase(en: "You have the newest version", tr: "En yeni sürümü kullanıyorsun")
    static let updFailed = Phrase(en: "The update did not work. If a window with the app opened, drag FrameDuplicate to Applications. Otherwise download it from the website.",
                                  tr: "Güncelleme olmadı. Uygulamanın olduğu bir pencere açıldıysa FrameDuplicate'i Applications'a sürükle. Açılmadıysa siteden indir.")
    static let updPage = Phrase(en: "Open website", tr: "Siteyi aç")
    static let quit = Phrase(en: "Quit FrameDuplicate", tr: "FrameDuplicate'ten Çık")
}

@MainActor
final class AppModel: ObservableObject {
    @Published var windows: [GameWindow] = []
    @Published var selected: CGWindowID?
    @Published var running = false
    @Published var busy = false
    @Published var allowed = CGPreflightScreenCaptureAccess()
    @Published var message: String?
    @Published var gameFPS = 0
    @Published var outFPS = 0
    @Published var aside = false
    @Published var multiplier: Int { didSet { UserDefaults.standard.set(multiplier, forKey: "multiplier") } }
    @Published var showStats: Bool {
        didSet {
            UserDefaults.standard.set(showStats, forKey: "showStats")
            engine?.showStats = showStats
        }
    }
    @Published var halfRate: Bool {
        didSet {
            UserDefaults.standard.set(halfRate, forKey: "halfRate")
            engine?.halfRate = halfRate
        }
    }
    @Published var look: Enhancement {
        didSet {
            let d = UserDefaults.standard
            d.set(look.sharpness, forKey: "sharpness")
            d.set(look.vibrance, forKey: "vibrance")
            d.set(look.contrast, forKey: "contrast")
            d.set(look.shadows, forKey: "shadows")
            engine?.look = look
        }
    }
    @Published var lang: Lang { didSet { UserDefaults.standard.set(lang.rawValue, forKey: "lang") } }

    private var engine: Engine?
    private var found: [CGWindowID: SCWindow] = [:]
    var onRunning: ((Bool) -> Void)?

    init() {
        Upgrade.importSettings()
        let d = UserDefaults.standard
        multiplier = d.object(forKey: "multiplier") as? Int ?? 2
        showStats = d.object(forKey: "showStats") as? Bool ?? true
        halfRate = d.bool(forKey: "halfRate")
        look = Enhancement(sharpness: d.integer(forKey: "sharpness"), vibrance: d.integer(forKey: "vibrance"),
                           contrast: d.integer(forKey: "contrast"), shadows: d.integer(forKey: "shadows"))
        lang = Lang(rawValue: d.string(forKey: "lang") ?? "en") ?? .en
        do {
            guard let url = Bundle.main.url(forResource: "Shaders", withExtension: "metal") else {
                throw PipelineError(text: "Shaders.metal is missing from the app.")
            }
            let e = try Engine(shaderSource: String(contentsOf: url, encoding: .utf8))
            e.showStats = showStats
            e.halfRate = halfRate
            e.look = look
            e.onStats = { [weak self] s, aside in
                self?.aside = aside
                self?.gameFPS = Int(s.gameFPS.rounded())
                self?.outFPS = Int(s.outputFPS.rounded())
            }
            e.onStop = { [weak self] reason in
                self?.running = false
                self?.aside = false
                self?.message = reason
                self?.onRunning?(false)
            }
            engine = e
        } catch {
            message = AppModel.describe(error)
        }
    }

    static func describe(_ e: Error) -> String { (e as? PipelineError)?.text ?? e.localizedDescription }

    func requestAccess() {
        if !CGPreflightScreenCaptureAccess() { CGRequestScreenCaptureAccess() }
        allowed = CGPreflightScreenCaptureAccess()
    }

    func refresh() async {
        allowed = CGPreflightScreenCaptureAccess()
        guard allowed, !running else { return }
        do {
            let list = try await Engine.windows()
            found = Dictionary(list.map { ($0.info.id, $0.window) }, uniquingKeysWith: { a, _ in a })
            windows = list.map { $0.info }
            if let s = selected, found[s] == nil { selected = nil }
        } catch {
            message = AppModel.describe(error)
        }
    }

    func toggle() {
        if running { engine?.stop() } else if let id = selected { start(id) }
    }

    /// Shortcut: the front window of the front app
    func toggleFront() {
        if running {
            engine?.stop()
            return
        }
        guard let pid = NSWorkspace.shared.frontmostApplication?.processIdentifier else { return }
        Task {
            await refresh()
            let own = windows.filter { $0.pid == pid }
            // The largest window of the app is the game
            let best = own.max { a, b in
                let x = found[a.id]?.frame ?? .zero, y = found[b.id]?.frame ?? .zero
                return x.width * x.height < y.width * y.height
            }
            guard let game = best else { return }
            selected = game.id
            start(game.id)
        }
    }

    private func start(_ id: CGWindowID) {
        guard let engine = engine, !busy, !running,
              let game = windows.first(where: { $0.id == id }), let sc = found[id] else { return }
        busy = true
        message = nil
        gameFPS = 0
        outFPS = 0
        Task {
            do {
                try await engine.start(game, window: sc, multiplier: multiplier)
                running = true
                onRunning?(true)
            } catch {
                message = AppModel.describe(error)
            }
            busy = false
        }
    }
}

/// The sliders work with fractions, the settings with whole numbers
extension Enhancement {
    var sharpnessLevel: Double { get { Double(sharpness) } set { sharpness = Int(newValue.rounded()) } }
    var vibranceLevel: Double { get { Double(vibrance) } set { vibrance = Int(newValue.rounded()) } }
    var contrastLevel: Double { get { Double(contrast) } set { contrast = Int(newValue.rounded()) } }
    var shadowsLevel: Double { get { Double(shadows) } set { shadows = Int(newValue.rounded()) } }
}

struct PanelView: View {
    @ObservedObject var m: AppModel
    @ObservedObject var updater: Updater
    @ObservedObject var old: OldFinder
    @State private var page = 0
    private let poll = Timer.publish(every: 2, on: .main, in: .common).autoconnect()

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(alignment: .top) {
                VStack(alignment: .leading, spacing: 4) {
                    Text(page == 0 ? S.title(m.lang) : S.picTitle(m.lang)).font(.system(size: 24, weight: .bold))
                    Text(page == 0 ? S.sub(m.lang) : S.picSub(m.lang)).foregroundStyle(.secondary)
                }
                Spacer()
                Picker("", selection: $m.lang) {
                    Text("EN").tag(Lang.en)
                    Text("TR").tag(Lang.tr)
                }
                .labelsHidden()
                .frame(width: 72)
            }

            Picker("", selection: $page) {
                Text(S.pageFrames(m.lang)).tag(0)
                Text(S.pagePicture(m.lang)).tag(1)
            }
            .pickerStyle(.segmented)
            .labelsHidden()
            .controlSize(.large)

            if !m.running {
                update
                if updater.state != .available && updater.state != .loading { oldVersions }
            }

            if page == 0 { frames } else { picture }

            Button(action: { m.toggle() }) {
                Text(m.running ? S.stop(m.lang) : S.start(m.lang)).font(.headline).frame(maxWidth: .infinity).padding(.vertical, 6)
            }
            .buttonStyle(.borderedProminent)
            .tint(m.running ? .red : .blue)
            .disabled(!m.running && (m.selected == nil || m.busy || !m.allowed))

            if page == 1 && !m.running && m.selected == nil {
                Text(S.pickFirst(m.lang)).font(.callout).foregroundStyle(.secondary)
            }
            if m.running && m.aside { Text(S.aside(m.lang)).font(.callout).foregroundStyle(.secondary) }
            if let t = m.message { Text(t).font(.callout).foregroundStyle(.red) }
            Toggle(S.stats(m.lang), isOn: $m.showStats)
            Text(S.keys(m.lang)).font(.caption).foregroundStyle(.secondary)
            HStack(spacing: 6) {
                Text("FrameDuplicate \(updater.version)").foregroundStyle(.secondary)
                Button(updater.state == .checking ? S.updChecking(m.lang) : updater.state == .current ? S.updCurrent(m.lang) : S.updCheck(m.lang)) {
                    updater.check(manual: true)
                }
                .buttonStyle(.link)
                .disabled(updater.state == .checking || updater.state == .loading)
                Spacer()
                Button(old.busy ? S.oldLooking(m.lang) : S.oldFind(m.lang)) { old.search() }
                    .buttonStyle(.link)
                    .disabled(old.busy || m.running)
            }
            .font(.caption)
        }
        .padding(20)
        .frame(minWidth: 420, minHeight: 640)
        .background(.ultraThinMaterial)
        .task { await m.refresh() }
        .onReceive(poll) { _ in Task { await m.refresh() } }
    }

    @ViewBuilder private var frames: some View {
        if !m.allowed {
            permission
        } else if m.running {
            numbers
        } else {
            list
        }

        Text(S.mult(m.lang)).font(.headline)
        Picker("", selection: $m.multiplier) {
            Text(S.off(m.lang)).tag(1)
            Text("2x").tag(2)
            Text("3x").tag(3)
            Text("4x").tag(4)
            Text("6x").tag(6)
            Text(S.auto(m.lang)).tag(0)
        }
        .pickerStyle(.segmented)
        .labelsHidden()
        .disabled(m.running)
        Text(m.multiplier == 0 ? S.autoHint(m.lang) : m.multiplier == 1 ? S.offHint(m.lang) : S.fixedHint(m.lang))
            .font(.callout).foregroundStyle(.secondary)
        if m.multiplier == 0 { Toggle(S.half(m.lang), isOn: $m.halfRate) }
    }

    /// The second page: ready-made looks and four sliders. Works live while a game runs.
    private var picture: some View {
        VStack(alignment: .leading, spacing: 14) {
            VStack(spacing: 10) {
                HStack(spacing: 10) {
                    card(S.off(m.lang), "circle.slash", Enhancement())
                    card(S.picSharp(m.lang), "sparkles", Enhancement.sharp)
                }
                HStack(spacing: 10) {
                    card(S.picVivid(m.lang), "paintpalette", Enhancement.vivid)
                    card(S.picDark(m.lang), "moon", Enhancement.dark)
                }
            }
            if ![Enhancement(), Enhancement.sharp, Enhancement.vivid, Enhancement.dark].contains(m.look) {
                Text(S.picCustom(m.lang)).font(.headline).foregroundStyle(.blue)
            }
            slider(S.sharpness(m.lang), $m.look.sharpnessLevel)
            slider(S.vibrance(m.lang), $m.look.vibranceLevel)
            slider(S.contrast(m.lang), $m.look.contrastLevel)
            slider(S.shadows(m.lang), $m.look.shadowsLevel)
        }
        .frame(maxHeight: .infinity, alignment: .top)
    }

    private func card(_ title: String, _ symbol: String, _ look: Enhancement) -> some View {
        let chosen = m.look == look
        return Button(action: { m.look = look }) {
            HStack(spacing: 10) {
                Image(systemName: symbol).font(.title3).foregroundStyle(chosen ? Color.accentColor : Color.secondary)
                Text(title).font(.headline)
                Spacer(minLength: 0)
            }
            .padding(14)
            .frame(maxWidth: .infinity)
            .contentShape(Rectangle())
            .background(RoundedRectangle(cornerRadius: 12).fill(chosen ? Color.accentColor.opacity(0.24) : Color.primary.opacity(0.07)))
            .overlay(RoundedRectangle(cornerRadius: 12).strokeBorder(chosen ? Color.accentColor : Color.clear, lineWidth: 1.5))
        }
        .buttonStyle(.plain)
    }

    private func slider(_ title: String, _ value: Binding<Double>) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            HStack {
                Text(title)
                Spacer()
                Text("\(Int(value.wrappedValue))%").monospacedDigit().foregroundStyle(.secondary)
            }
            Slider(value: value, in: 0...100)
        }
    }

    @ViewBuilder private var oldVersions: some View {
        if !old.copies.isEmpty {
            VStack(alignment: .leading, spacing: 8) {
                Text(S.oldTitle(m.lang)).font(.headline)
                ForEach(old.copies.prefix(4)) { c in
                    Text("\(c.url.lastPathComponent) · \(c.version) · \(ByteCountFormatter.string(fromByteCount: c.bytes, countStyle: .file))")
                        .font(.callout).foregroundStyle(.secondary).lineLimit(1).truncationMode(.middle)
                        .help(c.url.path)
                }
                if old.copies.count > 4 { Text("+ \(old.copies.count - 4)").font(.callout).foregroundStyle(.secondary) }
                Button(S.oldButton(m.lang)) { old.remove() }.disabled(old.busy)
            }
            .padding(12)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(RoundedRectangle(cornerRadius: 12).fill(Color.primary.opacity(0.07)))
        } else if let text = oldResult {
            Text(text).font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
        }
    }

    private var oldResult: String? {
        switch old.result {
        case .none: return nil
        case .nothing: return S.oldNone(m.lang)
        case .moved(let n): return String(format: S.oldMoved(m.lang), n)
        case .partly(let n, let left): return String(format: S.oldPartly(m.lang), n, left)
        }
    }

    @ViewBuilder private var update: some View {
        if updater.state == .available || updater.state == .loading || updater.state == .failed {
            VStack(alignment: .leading, spacing: 8) {
                if updater.state == .failed {
                    Text(S.updFailed(m.lang)).font(.callout)
                    Button(S.updPage(m.lang)) { NSWorkspace.shared.open(Release.page) }
                } else {
                    Text(String(format: S.updTitle(m.lang), updater.release?.version ?? "")).font(.headline)
                    Text(S.updBody(m.lang)).font(.callout).foregroundStyle(.secondary)
                    Button(updater.state == .loading ? S.updLoading(m.lang) : S.updButton(m.lang)) { updater.install() }
                        .buttonStyle(.borderedProminent)
                        .disabled(updater.state == .loading || m.busy)
                }
            }
            .fixedSize(horizontal: false, vertical: true)
            .padding(12)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(RoundedRectangle(cornerRadius: 12).fill(Color.accentColor.opacity(0.14)))
        }
    }

    private var permission: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text(S.perm(m.lang))
            Button(S.permBtn(m.lang)) {
                m.requestAccess()
                if let u = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture") {
                    NSWorkspace.shared.open(u)
                }
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
    }

    private var numbers: some View {
        HStack(spacing: 28) {
            VStack(alignment: .leading) {
                Text("\(m.gameFPS)").font(.system(size: 44, weight: .bold)).monospacedDigit()
                Text(S.game(m.lang)).foregroundStyle(.secondary)
            }
            Image(systemName: "arrow.right").font(.title2).foregroundStyle(.secondary)
            VStack(alignment: .leading) {
                Text("\(m.outFPS)").font(.system(size: 44, weight: .bold)).monospacedDigit().foregroundStyle(.blue)
                Text(S.out(m.lang)).foregroundStyle(.secondary)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
    }

    private var list: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text(S.choose(m.lang)).font(.headline)
            if m.windows.isEmpty {
                Text(S.none(m.lang)).foregroundStyle(.secondary)
                Spacer()
            } else {
                ScrollView {
                    VStack(spacing: 2) {
                        ForEach(m.windows) { w in
                            Button(action: { m.selected = w.id }) { row(w) }.buttonStyle(.plain)
                        }
                    }
                }
            }
        }
        .frame(maxHeight: .infinity, alignment: .top)
    }

    private func row(_ w: GameWindow) -> some View {
        HStack(spacing: 10) {
            if let i = w.icon { Image(nsImage: i).resizable().frame(width: 30, height: 30) }
            VStack(alignment: .leading, spacing: 1) {
                Text(w.title).lineLimit(1)
                Text(w.appName).font(.caption).foregroundStyle(.secondary).lineLimit(1)
            }
            Spacer()
        }
        .padding(8)
        .contentShape(Rectangle())
        .background(RoundedRectangle(cornerRadius: 8).fill(m.selected == w.id ? Color.accentColor.opacity(0.28) : Color.clear))
    }
}

@MainActor
final class AppDelegate: NSObject, NSApplicationDelegate {
    private var window: NSWindow?
    private var item: NSStatusItem?
    private var model: AppModel?

    func applicationDidFinishLaunching(_ notification: Notification) {
        let m = AppModel()
        let updater = Updater()
        let old = OldFinder(version: updater.version)
        model = m
        _ = Upgrade.renewPermission(version: updater.version)
        m.requestAccess()
        m.onRunning = { [weak self] on in
            // As an accessory the overlay may also appear above full-screen games
            NSApp.setActivationPolicy(on ? .accessory : .regular)
            self?.item?.button?.title = on ? "⚡︎ FD" : "FD"
        }

        let w = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 440, height: 700),
                         styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView],
                         backing: .buffered, defer: false)
        w.title = "FrameDuplicate"
        w.titlebarAppearsTransparent = true
        w.isOpaque = false
        w.backgroundColor = .clear
        w.isReleasedWhenClosed = false
        w.contentView = NSHostingView(rootView: PanelView(m: m, updater: updater, old: old))
        w.center()
        w.makeKeyAndOrderFront(nil)
        window = w

        let i = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
        i.button?.title = "FD"
        let menu = NSMenu()
        let show = NSMenuItem(title: S.show(m.lang), action: #selector(showPanel), keyEquivalent: "")
        let quit = NSMenuItem(title: S.quit(m.lang), action: #selector(quitApp), keyEquivalent: "q")
        show.target = self
        quit.target = self
        menu.addItem(show)
        menu.addItem(quit)
        i.menu = menu
        item = i

        Hotkeys.install([(id: 1, code: kVK_ANSI_F), (id: 2, code: kVK_ANSI_O)]) { id in
            MainActor.assumeIsolated {
                if id == 1 { m.toggleFront() } else { m.showStats.toggle() }
            }
        }
        NSApp.activate(ignoringOtherApps: true)
        updater.check(manual: false)
        old.start()
    }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        showPanel()
        return true
    }

    @objc private func showPanel() {
        window?.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }

    @objc private func quitApp() { NSApp.terminate(nil) }
}
