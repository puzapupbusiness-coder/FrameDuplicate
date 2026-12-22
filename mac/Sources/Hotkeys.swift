import Carbon.HIToolbox
import Foundation

/// Global shortcuts. This Carbon call needs no extra permission.
final class Hotkeys {
    static var action: ((UInt32) -> Void)?
    private static var refs: [EventHotKeyRef?] = []

    static func install(_ keys: [(id: UInt32, code: Int)], action: @escaping (UInt32) -> Void) {
        self.action = action
        var spec = EventTypeSpec(eventClass: OSType(kEventClassKeyboard), eventKind: UInt32(kEventHotKeyPressed))
        InstallEventHandler(GetApplicationEventTarget(), { _, event, _ in
            var hot = EventHotKeyID()
            GetEventParameter(event, EventParamName(kEventParamDirectObject), EventParamType(typeEventHotKeyID), nil,
                              MemoryLayout<EventHotKeyID>.size, nil, &hot)
            let id = hot.id
            DispatchQueue.main.async { Hotkeys.action?(id) }
            return noErr
        }, 1, &spec, nil, nil)
        for k in keys {
            var ref: EventHotKeyRef?
            let status = RegisterEventHotKey(UInt32(k.code), UInt32(controlKey | optionKey),
                                             EventHotKeyID(signature: OSType(0x4642_4B59), id: k.id),
                                             GetApplicationEventTarget(), 0, &ref)
            if status != noErr { NSLog("FrameDuplicate: shortcut %u is taken", k.id) }
            refs.append(ref)
        }
    }
}
