// winid OWNER [TITLE-SUBSTRING]: prints the id of OWNER's largest on-screen window (for screencapture -l)
import CoreGraphics
import Foundation
let args = CommandLine.arguments
let owner = args.count > 1 ? args[1] : "PPSSPP"
let title = args.count > 2 ? args[2] : ""
let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as? [[String: Any]] ?? []
var best = 0, bestArea = 0.0
for w in list {
    guard let o = w[kCGWindowOwnerName as String] as? String, o.contains(owner) else { continue }
    let name = w[kCGWindowName as String] as? String ?? ""
    if !title.isEmpty && !name.contains(title) { continue }
    let b = w[kCGWindowBounds as String] as? [String: Double] ?? [:]
    let area = (b["Width"] ?? 0) * (b["Height"] ?? 0)
    if area > bestArea { bestArea = area; best = w[kCGWindowNumber as String] as? Int ?? 0 }
}
if best != 0 { print(best) }
