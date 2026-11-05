// hidkey KEYCODE [HOLD_SECONDS]: presses a key at the HID level (what Dolphin's Quartz keyboard input reads)
import CoreGraphics
import Foundation
let args = CommandLine.arguments
let code = CGKeyCode(UInt16(args.count > 1 ? args[1] : "36") ?? 36)
let hold = args.count > 2 ? Double(args[2]) ?? 0.2 : 0.2
let src = CGEventSource(stateID: .hidSystemState)
CGEvent(keyboardEventSource: src, virtualKey: code, keyDown: true)?.post(tap: .cghidEventTap)
Thread.sleep(forTimeInterval: hold)
CGEvent(keyboardEventSource: src, virtualKey: code, keyDown: false)?.post(tap: .cghidEventTap)
