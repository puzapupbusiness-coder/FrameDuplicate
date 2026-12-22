import AppKit
import CryptoKit
import SwiftUI

/// Updates FrameDuplicate from its GitHub releases: looks for a newer version, downloads the DMG, swaps the app.
struct Release: Equatable, Sendable {
    let version: String
    let url: URL
    let size: Int
    let sha256: String

    static let api = URL(string: "https://api.github.com/repos/puzapupbusiness-coder/FrameDuplicate/releases/latest")!
    static let page = URL(string: "https://github.com/puzapupbusiness-coder/FrameDuplicate/releases/latest")!
    private static let own = "https://github.com/puzapupbusiness-coder/frameduplicate/releases/download/"

    /// "4.36" is newer than "4.9"
    static func newer(_ a: String, than b: String) -> Bool {
        func numbers(_ s: String) -> [Int]? {
            let p = s.split(separator: ".", omittingEmptySubsequences: false).map { Int($0) }
            return p.contains(where: { $0 == nil }) ? nil : p.compactMap { $0 }
        }
        guard let x = numbers(a), let y = numbers(b) else { return false }
        for i in 0..<max(x.count, y.count) {
            let p = i < x.count ? x[i] : 0, q = i < y.count ? y[i] : 0
            if p != q { return p > q }
        }
        return false
    }

    /// The newest release if it is newer than `current`, otherwise nil
    static func find(api: URL = Release.api, current: String) async throws -> Release? {
        struct Answer: Decodable {
            struct Asset: Decodable { let name: String, size: Int, digest: String?, browser_download_url: URL }
            let tag_name: String
            let assets: [Asset]
        }
        var request = URLRequest(url: api, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: 15)
        request.setValue("application/vnd.github+json", forHTTPHeaderField: "Accept")
        let (data, response) = try await URLSession.shared.data(for: request)
        guard (response as? HTTPURLResponse)?.statusCode == 200 else { throw PipelineError(text: "The server did not answer.") }
        let answer = try JSONDecoder().decode(Answer.self, from: data)
        let version = answer.tag_name.hasPrefix("v") ? String(answer.tag_name.dropFirst()) : answer.tag_name
        guard newer(version, than: current) else { return nil }
        guard let dmg = answer.assets.first(where: { $0.name == "FrameDuplicate-Mac.dmg" }),
              let digest = dmg.digest, digest.hasPrefix("sha256:"),
              // only this project's own files
              api != Release.api || dmg.browser_download_url.absoluteString.lowercased().hasPrefix(own) else {
            throw PipelineError(text: "The new version has no usable file.")
        }
        return Release(version: version, url: dmg.browser_download_url, size: dmg.size, sha256: String(digest.dropFirst(7)))
    }

    func download() async throws -> URL {
        let (file, response) = try await URLSession.shared.download(from: url)
        let dmg = FileManager.default.temporaryDirectory.appendingPathComponent("FrameDuplicate-\(UUID().uuidString).dmg")
        try FileManager.default.moveItem(at: file, to: dmg)
        let data = try Data(contentsOf: dmg, options: .mappedIfSafe)
        let sum = SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined()
        guard (response as? HTTPURLResponse)?.statusCode == 200, data.count == size, sum == sha256 else {
            try? FileManager.default.removeItem(at: dmg)
            throw PipelineError(text: "The download is damaged.")
        }
        return dmg
    }

    /// Where the running app should be replaced. Opened straight from the DMG or from a hidden system folder,
    /// there is nothing to replace: then it goes to Applications.
    static func target(for app: URL) -> URL {
        let p = app.path
        let loose = p.hasPrefix("/Volumes/") || p.contains("/AppTranslocation/")
        return loose ? URL(fileURLWithPath: "/Applications/FrameDuplicate.app") : app
    }

    /// Checks the app in the DMG and puts it in the place of `app`. The old one stays untouched if anything fails.
    func install(_ dmg: URL, over app: URL) throws {
        let files = FileManager.default
        let mount = files.temporaryDirectory.appendingPathComponent("FrameDuplicate-\(UUID().uuidString)")
        try files.createDirectory(at: mount, withIntermediateDirectories: true)
        defer { try? files.removeItem(at: mount) }
        try Release.run("/usr/bin/hdiutil", "attach", dmg.path, "-nobrowse", "-readonly", "-noautoopen", "-mountpoint", mount.path)
        defer { try? Release.run("/usr/bin/hdiutil", "detach", mount.path, "-force") }

        let fresh = mount.appendingPathComponent("FrameDuplicate.app")
        let info = NSDictionary(contentsOf: fresh.appendingPathComponent("Contents/Info.plist"))
        guard info?["CFBundleIdentifier"] as? String == "app.frameduplicate.mac",
              info?["CFBundleShortVersionString"] as? String == version else {
            throw PipelineError(text: "The download is not the expected version.")
        }
        try Release.run("/usr/bin/codesign", "--verify", "--deep", "--strict", fresh.path)

        let staged = app.deletingLastPathComponent().appendingPathComponent(".FrameDuplicate-\(UUID().uuidString).app")
        defer { try? files.removeItem(at: staged) }
        try Release.run("/usr/bin/ditto", fresh.path, staged.path)
        if files.fileExists(atPath: app.path) {
            _ = try files.replaceItemAt(app, withItemAt: staged)
        } else {
            try files.moveItem(at: staged, to: app)
        }
    }

    private static func run(_ tool: String, _ arguments: String...) throws {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: tool)
        p.arguments = arguments
        p.standardOutput = FileHandle.nullDevice
        p.standardError = FileHandle.nullDevice
        try p.run()
        p.waitUntilExit()
        if p.terminationStatus != 0 {
            throw PipelineError(text: "\(URL(fileURLWithPath: tool).lastPathComponent) failed (\(p.terminationStatus)).")
        }
    }
}

@MainActor
final class Updater: ObservableObject {
    enum State: Equatable { case idle, checking, current, available, loading, failed }
    @Published private(set) var state = State.idle
    @Published private(set) var release: Release?
    let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "0"

    /// Not `manual`: the check at the start, which stays silent when there is no connection
    func check(manual: Bool) {
        guard state != .checking, state != .loading else { return }
        state = manual ? .checking : .idle
        Task {
            do {
                release = try await Release.find(current: version)
                state = release != nil ? .available : (manual ? .current : .idle)
            } catch {
                NSLog("Update check: %@", AppModel.describe(error))
                if manual { state = .failed }
            }
        }
    }

    func install() {
        guard let release = release, state == .available else { return }
        state = .loading
        Task {
            var dmg: URL?
            do {
                let file = try await release.download()
                dmg = file
                let app = Release.target(for: Bundle.main.bundleURL)
                try await Task.detached { try release.install(file, over: app) }.value
                try? FileManager.default.removeItem(at: file)
                restart(app)
            } catch {
                NSLog("Update: %@", AppModel.describe(error))
                state = .failed
                // The new version is here but this Mac did not let us replace the app: the person can drag it
                if let file = dmg { NSWorkspace.shared.open(file) }
            }
        }
    }

    private func restart(_ app: URL) {
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/bin/sh")
        p.arguments = ["-c", "while /bin/kill -0 \"$0\" 2>/dev/null; do /bin/sleep 0.2; done; /usr/bin/open \"$1\"",
                       String(ProcessInfo.processInfo.processIdentifier), app.path]
        do {
            try p.run()
            NSApp.terminate(nil)
        } catch {
            state = .failed
        }
    }
}

/// Moving from an older version to this one
enum Upgrade {
    /// First start: take over the settings of FrameBoost, the name before 4.35
    static func importSettings(from old: UserDefaults? = UserDefaults(suiteName: "app.frameboost.mac"), to new: UserDefaults = .standard) {
        let keys = ["multiplier", "showStats", "lang"]
        guard let old = old, keys.allSatisfy({ new.object(forKey: $0) == nil }) else { return }
        for k in keys { if let v = old.object(forKey: k) { new.set(v, forKey: k) } }
    }

    /// macOS ties the Screen Recording permission to one exact build of an app without a paid certificate. After an
    /// update the switch in System Settings looks on but does nothing. Remove that dead entry, so macOS asks again.
    static func renewPermission(version: String) -> Bool {
        let d = UserDefaults.standard
        let changed = d.string(forKey: "lastVersion") != version
        d.set(version, forKey: "lastVersion")
        guard changed, !CGPreflightScreenCaptureAccess() else { return false }
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/usr/bin/tccutil")
        p.arguments = ["reset", "ScreenCapture", "app.frameduplicate.mac"]
        p.standardOutput = FileHandle.nullDevice
        p.standardError = FileHandle.nullDevice
        guard (try? p.run()) != nil else { return false }
        p.waitUntilExit()
        return p.terminationStatus == 0
    }
}
