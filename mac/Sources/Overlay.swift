import AppKit
import Metal
import QuartzCore

final class OverlayView: NSView {
    let metal = CAMetalLayer()
    let label = CATextLayer()

    init(device: MTLDevice) {
        super.init(frame: .zero)
        wantsLayer = true
        layer = CALayer()
        metal.device = device
        metal.pixelFormat = .bgra8Unorm
        metal.framebufferOnly = true
        metal.isOpaque = false
        metal.maximumDrawableCount = 3
        metal.displaySyncEnabled = true
        metal.colorspace = CGColorSpace(name: CGColorSpace.displayP3)
        layer?.addSublayer(metal)
        label.fontSize = 13
        label.font = NSFont.monospacedDigitSystemFont(ofSize: 13, weight: .semibold)
        label.foregroundColor = NSColor.white.cgColor
        label.backgroundColor = NSColor.black.withAlphaComponent(0.55).cgColor
        label.cornerRadius = 6
        label.alignmentMode = .center
        label.isHidden = true
        layer?.addSublayer(label)
    }

    required init?(coder: NSCoder) { nil }

    func arrange(points: CGSize, scale: CGFloat, pixels: CGSize) {
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        metal.frame = CGRect(origin: .zero, size: points)
        metal.contentsScale = scale
        metal.drawableSize = pixels
        label.contentsScale = scale
        label.frame = CGRect(x: 12, y: points.height - 34, width: 132, height: 20)
        CATransaction.commit()
    }

    func setLabel(_ text: String?) {
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        label.isHidden = text == nil
        if let text = text { label.string = text }
        CATransaction.commit()
    }
}

/// Click-through window above the game
final class OverlayWindow: NSPanel {
    init(view: OverlayView) {
        super.init(contentRect: NSRect(x: 0, y: 0, width: 100, height: 100),
                   styleMask: [.borderless, .nonactivatingPanel], backing: .buffered, defer: false)
        isOpaque = false                 // macOS then still counts the game as visible and does not slow it down
        backgroundColor = .clear
        hasShadow = false
        ignoresMouseEvents = true
        hidesOnDeactivate = false
        isReleasedWhenClosed = false
        animationBehavior = .none
        level = .screenSaver
        collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .stationary, .ignoresCycle]
        contentView = view
    }

    override var canBecomeKey: Bool { false }
    override var canBecomeMain: Bool { false }
}
