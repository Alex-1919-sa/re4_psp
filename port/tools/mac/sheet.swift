// sheet DIR OUT.jpg [COLS]: contact sheet of DIR/s*.png (PPSSPP window chrome cropped, file names written on each)
import AppKit
let a = CommandLine.arguments
guard a.count >= 3 else { print("usage: sheet DIR OUT.jpg [COLS]"); exit(1) }
let cols = a.count > 3 ? Int(a[3]) ?? 3 : 3
let fm = FileManager.default
let names = ((try? fm.contentsOfDirectory(atPath: a[1])) ?? []).filter { $0.hasPrefix("s") && $0.hasSuffix(".png") }.sorted()
let imgs = names.compactMap { NSImage(contentsOfFile: a[1] + "/" + $0) }
guard let first = imgs.first else { print("no s*.png in \(a[1])"); exit(1) }
let fw = first.size.width, fh = first.size.height
let crop = NSRect(x: 0, y: fh * 0.14, width: fw, height: fh * 0.67)          // AppKit origin is bottom-left
let tw: CGFloat = 480, th = tw * crop.height / crop.width
let rows = (imgs.count + cols - 1) / cols
let out = NSImage(size: NSSize(width: tw * CGFloat(cols), height: th * CGFloat(rows)))
out.lockFocus()
NSColor.black.setFill(); NSRect(origin: .zero, size: out.size).fill()
for (i, im) in imgs.enumerated() {
    let x = CGFloat(i % cols) * tw, y = out.size.height - CGFloat(i / cols + 1) * th
    im.draw(in: NSRect(x: x, y: y, width: tw, height: th), from: crop, operation: .copy, fraction: 1)
    (names[i] as NSString).draw(at: NSPoint(x: x + 6, y: y + th - 20),
        withAttributes: [.foregroundColor: NSColor.yellow, .font: NSFont.boldSystemFont(ofSize: 14)])
}
out.unlockFocus()
let rep = NSBitmapImageRep(data: out.tiffRepresentation!)!
try! rep.representation(using: .jpeg, properties: [.compressionFactor: 0.85])!.write(to: URL(fileURLWithPath: a[2]))
