import CoreGraphics
import CoreMedia
import CoreVideo
import Foundation
import ScreenCaptureKit

/// Captures one window (also while our overlay covers it) and hands every new picture to the pipeline
final class Capture: NSObject, SCStreamOutput, SCStreamDelegate {
    private let pipeline: Pipeline
    private let queue = DispatchQueue(label: "frameduplicate.capture", qos: .userInteractive)
    private var stream: SCStream?
    private let onStop: (String) -> Void

    init(pipeline: Pipeline, onStop: @escaping (String) -> Void) {
        self.pipeline = pipeline
        self.onStop = onStop
    }

    private static func configuration(width: Int, height: Int) -> SCStreamConfiguration {
        let c = SCStreamConfiguration()
        c.width = max(width, 2)
        c.height = max(height, 2)
        c.pixelFormat = kCVPixelFormatType_32BGRA
        c.minimumFrameInterval = CMTime(value: 1, timescale: 240)   // faster than any Mac display: no limit
        c.queueDepth = 8                                            // room for short delays
        c.showsCursor = false                                       // the real cursor is drawn above the overlay
        c.capturesAudio = false
        c.captureResolution = .best
        c.ignoreShadowsSingleWindow = true
        c.colorSpaceName = CGColorSpace.displayP3
        return c
    }

    func start(window: SCWindow, width: Int, height: Int) async throws {
        let filter = SCContentFilter(desktopIndependentWindow: window)
        let s = SCStream(filter: filter, configuration: Capture.configuration(width: width, height: height), delegate: self)
        try s.addStreamOutput(self, type: .screen, sampleHandlerQueue: queue)
        try await s.startCapture()
        stream = s
    }

    func resize(width: Int, height: Int) {
        stream?.updateConfiguration(Capture.configuration(width: width, height: height)) { error in
            if let error = error { NSLog("FrameDuplicate: resize failed: %@", error.localizedDescription) }
        }
    }

    func stop() {
        stream?.stopCapture { _ in }
        stream = nil
    }

    func stream(_ stream: SCStream, didOutputSampleBuffer sampleBuffer: CMSampleBuffer, of type: SCStreamOutputType) {
        guard type == .screen, sampleBuffer.isValid,
              let list = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, createIfNecessary: false) as? [[SCStreamFrameInfo: Any]],
              let raw = list.first?[.status] as? Int, raw == SCFrameStatus.complete.rawValue,
              let buffer = CMSampleBufferGetImageBuffer(sampleBuffer) else { return }
        // Host clock seconds: the same clock as CACurrentMediaTime and the display link
        pipeline.submit(buffer, time: CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sampleBuffer)))
    }

    func stream(_ stream: SCStream, didStopWithError error: Error) {
        onStop(error.localizedDescription)
    }
}
