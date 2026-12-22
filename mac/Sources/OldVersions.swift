import AppKit
import SwiftUI

/// An older FrameDuplicate or FrameBoost that is still on this Mac
struct OldCopy: Identifiable, Equatable, Sendable {
    let url: URL
    let version: String
    let bytes: Int64
    var id: String { url.path }
}

enum OldVersions {
    static let apps = ["app.frameduplicate.mac", "app.frameboost.mac"]

    /// Is this app an older version of ours? Never the running copy, a newer or equal version, or something on a
    /// mounted disk image or already in the Trash.
    static func app(_ url: URL, own: URL, current: String) -> OldCopy? {
        let path = url.resolvingSymlinksInPath().path
        guard path != own.resolvingSymlinksInPath().path, !path.hasPrefix("/Volumes/"), !path.contains("/AppTranslocation/"),
              !path.contains("/.Trash/"),
              let info = NSDictionary(contentsOf: url.appendingPathComponent("Contents/Info.plist")),
              let id = info["CFBundleIdentifier"] as? String, apps.contains(id),
              let version = info["CFBundleShortVersionString"] as? String,
              id == "app.frameboost.mac" || Release.newer(current, than: version) else { return nil }
        return OldCopy(url: url, version: version, bytes: size(url))
    }

    /// Is this a downloaded disk image of ours that is no longer needed? The version is read from the app inside.
    static func image(_ url: URL, current: String) -> OldCopy? {
        let files = FileManager.default
        let mount = files.temporaryDirectory.appendingPathComponent("FrameDuplicate-\(UUID().uuidString)")
        guard (try? files.createDirectory(at: mount, withIntermediateDirectories: true)) != nil else { return nil }
        defer { try? files.removeItem(at: mount) }
        do {
            try Release.run("/usr/bin/hdiutil", "attach", url.path, "-nobrowse", "-readonly", "-noautoopen", "-mountpoint", mount.path)
        } catch {
            return nil
        }
        defer { try? Release.run("/usr/bin/hdiutil", "detach", mount.path, "-force") }
        for name in ["FrameDuplicate.app", "FrameBoost.app"] {
            let info = NSDictionary(contentsOf: mount.appendingPathComponent(name).appendingPathComponent("Contents/Info.plist"))
            if let id = info?["CFBundleIdentifier"] as? String, apps.contains(id),
               let version = info?["CFBundleShortVersionString"] as? String,
               id == "app.frameboost.mac" || !Release.newer(version, than: current) {
                return OldCopy(url: url, version: version, bytes: size(url))
            }
        }
        return nil
    }

    /// Looks through folders, not below them
    static func search(_ folders: [URL], own: URL, current: String) -> [OldCopy] {
        var found: [OldCopy] = []
        for folder in folders {
            let items = (try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil)) ?? []
            for item in items.sorted(by: { $0.path < $1.path }) {
                let name = item.lastPathComponent.lowercased()
                guard name.hasPrefix("frameduplicate") || name.hasPrefix("frameboost") else { continue }
                if name.hasSuffix(".app"), let copy = app(item, own: own, current: current) { found.append(copy) }
                // Opened straight from a disk image: that image is still needed
                if name.hasSuffix(".dmg"), !own.path.hasPrefix("/Volumes/"), !own.path.contains("/AppTranslocation/"),
                   let copy = image(item, current: current) { found.append(copy) }
            }
        }
        return found
    }

    static func size(_ url: URL) -> Int64 {
        let keys: Set<URLResourceKey> = [.isRegularFileKey, .fileSizeKey]
        func one(_ u: URL) -> Int64 {
            guard let v = try? u.resourceValues(forKeys: keys), v.isRegularFile == true else { return 0 }
            return Int64(v.fileSize ?? 0)
        }
        var total = one(url)
        if let all = FileManager.default.enumerator(at: url, includingPropertiesForKeys: Array(keys)) {
            for case let u as URL in all { total += one(u) }
        }
        return total
    }

    /// To the Trash, from where it can be put back. Returns how many were moved.
    static func trash(_ copies: [OldCopy]) -> Int {
        copies.filter { (try? FileManager.default.trashItem(at: $0.url, resultingItemURL: nil)) != nil }.count
    }
}

@MainActor
final class OldFinder: ObservableObject {
    enum Result: Equatable { case none, nothing, moved(Int), partly(Int, Int) }
    @Published private(set) var copies: [OldCopy] = []
    @Published private(set) var busy = false
    @Published private(set) var result = Result.none
    private let version: String
    init(version: String) { self.version = version }

    private static let home = FileManager.default.homeDirectoryForCurrentUser
    private static let programs = [URL(fileURLWithPath: "/Applications"), home.appendingPathComponent("Applications")]
    private static let personal = [home.appendingPathComponent("Downloads"), home.appendingPathComponent("Desktop")]

    /// Copies that macOS already knows
    private var known: [URL] { OldVersions.apps.flatMap { NSWorkspace.shared.urlsForApplications(withBundleIdentifier: $0) } }

    /// At the start: only the Applications folders. Looking into Downloads makes macOS ask for permission.
    func start() {
        let places = OldFinder.programs.map { $0.path + "/" }
        look(at: known.filter { u in places.contains { u.path.hasPrefix($0) } }, in: [], manual: false)
    }

    /// When the person asks for it: also Downloads and the Desktop
    func search() { look(at: known, in: OldFinder.programs + OldFinder.personal, manual: true) }

    private func look(at apps: [URL], in folders: [URL], manual: Bool) {
        guard !busy else { return }
        busy = true
        result = .none
        let own = Bundle.main.bundleURL, current = version
        let running = Set(NSWorkspace.shared.runningApplications.compactMap { $0.bundleURL?.path })
        Task {
            let found = await Task.detached { () -> [OldCopy] in
                let all = apps.compactMap { OldVersions.app($0, own: own, current: current) }
                    + OldVersions.search(folders, own: own, current: current)
                var seen = Set<String>()
                return all.filter { !running.contains($0.url.path) && seen.insert($0.url.resolvingSymlinksInPath().path).inserted }
            }.value
            copies = found
            busy = false
            if manual && found.isEmpty { result = .nothing }
        }
    }

    func remove() {
        guard !busy, !copies.isEmpty else { return }
        busy = true
        let list = copies
        Task {
            let moved = await Task.detached { OldVersions.trash(list) }.value
            copies = []
            busy = false
            result = moved == list.count ? .moved(moved) : .partly(moved, list.count - moved)
        }
    }
}
