// tile OUT.jpg COLS CELLW "path|label|l,t,r,b" ...: contact sheet; each cell crops the image to the fraction box
// (left, top, right, bottom of the image, 0..1; top-down) and writes the label (use \n for a second line).
import AppKit
let a = CommandLine.arguments
guard a.count >= 5, let cols = Int(a[2]), let cw = Double(a[3]) else { print("usage: tile OUT COLS CELLW item..."); exit(1) }
struct Cell { let im: NSImage?; let label: String; let box: [Double] }
let cells: [Cell] = a[4...].map { s in
    let p = s.components(separatedBy: "|")
    let box = (p.count > 2 ? p[2] : "0,0,1,1").split(separator: ",").compactMap { Double($0) }
    return Cell(im: NSImage(contentsOfFile: p[0]), label: p.count > 1 ? p[1].replacingOccurrences(of: "\\n", with: "\n") : "", box: box.count == 4 ? box : [0, 0, 1, 1])
}
let tw = CGFloat(cw), th = tw * 272 / 480, bar: CGFloat = 40
let rows = (cells.count + cols - 1) / cols
let out = NSImage(size: NSSize(width: tw * CGFloat(cols), height: (th + bar) * CGFloat(rows)))
out.lockFocus()
NSColor(white: 0.1, alpha: 1).setFill(); NSRect(origin: .zero, size: out.size).fill()
let att: [NSAttributedString.Key: Any] = [.foregroundColor: NSColor.yellow, .font: NSFont.boldSystemFont(ofSize: 13)]
for (i, c) in cells.enumerated() {
    let x = CGFloat(i % cols) * tw, y = out.size.height - CGFloat(i / cols + 1) * (th + bar)
    if let im = c.im {
        let w = im.size.width, h = im.size.height
        let src = NSRect(x: w * c.box[0], y: h * (1 - c.box[3]), width: w * (c.box[2] - c.box[0]), height: h * (c.box[3] - c.box[1]))
        let s = min(tw / src.width, th / src.height)
        let dw = src.width * s, dh = src.height * s
        im.draw(in: NSRect(x: x + (tw - dw) / 2, y: y + (th - dh) / 2, width: dw, height: dh), from: src, operation: .copy, fraction: 1)
    } else {
        ("missing" as NSString).draw(at: NSPoint(x: x + 8, y: y + th / 2), withAttributes: att)
    }
    (c.label as NSString).draw(in: NSRect(x: x + 6, y: y + th + 2, width: tw - 12, height: bar - 4), withAttributes: att)
}
out.unlockFocus()
let rep = NSBitmapImageRep(data: out.tiffRepresentation!)!
try! rep.representation(using: .jpeg, properties: [.compressionFactor: 0.85])!.write(to: URL(fileURLWithPath: a[1]))
