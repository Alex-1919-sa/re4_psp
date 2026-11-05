// sbs OUT LEFT RIGHT [LABEL_L LABEL_R]: puts two screenshots side by side (same height), labels on top
import AppKit
let a = CommandLine.arguments
guard a.count >= 4, let l = NSImage(contentsOfFile: a[2]), let r = NSImage(contentsOfFile: a[3]) else { exit(1) }
let h: CGFloat = 540, bar: CGFloat = 36
func w(_ i: NSImage) -> CGFloat { i.size.width * h / i.size.height }
let size = NSSize(width: w(l) + w(r) + 12, height: h + bar)
let out = NSImage(size: size)
out.lockFocus()
NSColor(white: 0.12, alpha: 1).setFill(); NSRect(origin: .zero, size: size).fill()
l.draw(in: NSRect(x: 0, y: 0, width: w(l), height: h))
r.draw(in: NSRect(x: w(l) + 12, y: 0, width: w(r), height: h))
let att: [NSAttributedString.Key: Any] = [.font: NSFont.boldSystemFont(ofSize: 22), .foregroundColor: NSColor.white]
(a.count > 4 ? a[4] : "Dolphin").draw(at: NSPoint(x: 10, y: h + 6), withAttributes: att)
(a.count > 5 ? a[5] : "PSP port (PPSSPP)").draw(at: NSPoint(x: w(l) + 22, y: h + 6), withAttributes: att)
out.unlockFocus()
let rep = NSBitmapImageRep(data: out.tiffRepresentation!)!
try! rep.representation(using: .jpeg, properties: [.compressionFactor: 0.8])!.write(to: URL(fileURLWithPath: a[1]))
