import Foundation

// Same memory layout as HudParams in Shaders.metal
struct HudParams {
    var tolerance: Float = 1.5 / 255
    var holdDiff: Float = 0.2
    var edgeRate: Float = 0.15
    var pinEdge: Float = 0.6
    var frames: Int32 = 5
    var established: Int32 = 32
    var holdDecay: Int32 = 4
    var cap: Int32 = 96
}

/// How to treat crosshair, hotbar, maps and text. The defaults suit any game, a few known games get their own values.
struct GameProfile {
    var name = ""
    var hud = HudParams()
    var singleCost: Float = 1.3      // no good match above this: one picture instead of a double image

    static func pick(app: String, title: String) -> GameProfile {
        let a = app.lowercased(), t = title.lowercased()
        var p = GameProfile()
        if a.contains("minecraft") || t.contains("minecraft") {
            // solid hotbar, a crosshair that inverts what is behind it
            p.name = "Minecraft"
            p.hud.frames = 4
            p.hud.established = 24
            p.hud.holdDiff = 0.35
            p.hud.holdDecay = 3
        } else if a.contains("roblox") {
            p.name = "Roblox"
            p.hud.holdDiff = 0.25
        } else if a.contains("fortnite") {
            // animated screen elements, fast flicks, many particles
            p.name = "Fortnite"
            p.hud.frames = 6
            p.hud.established = 48
            p.hud.holdDiff = 0.15
            p.hud.holdDecay = 6
            p.singleCost = 1.0
        } else if a.contains("dead by daylight") || t.contains("dead by daylight") {
            // film grain
            p.name = "Dead by Daylight"
            p.hud.tolerance = 3.0 / 255
            p.hud.frames = 6
            p.hud.established = 40
            p.hud.holdDiff = 0.15
            p.singleCost = 1.15
        } else if a.contains("counter-strike") || a == "cs2" || a.contains("valorant") {
            p.name = "Shooter"
            p.hud.frames = 4
            p.hud.established = 24
            p.singleCost = 1.15
        }
        return p
    }
}
