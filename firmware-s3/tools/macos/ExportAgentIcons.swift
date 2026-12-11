// Render the installed application icons for the black AMOLED surface.
import AppKit
import Foundation
let output = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
try FileManager.default.createDirectory(at: output, withIntermediateDirectories: true)
let apps = [("codex", "ChatGPT"), ("workbuddy", "WorkBuddy"), ("grok", "Grok Bot"),
    ("dsh", "DSH Desktop"), ("muse", "Muse"), ("claude", "Claude")]
for (id, name) in apps {
    let image = id == "codex"
        ? NSImage(contentsOfFile: "/Applications/ChatGPT.app/Contents/Resources/icon-codex-dark-color.png")!
        : NSWorkspace.shared.icon(forFile: "/Applications/\(name).app")
    let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: 48, pixelsHigh: 48,
        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
        colorSpaceName: .deviceRGB, bytesPerRow: 192, bitsPerPixel: 32)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)
    NSGraphicsContext.current?.imageInterpolation = .high
    NSColor.black.setFill(); NSRect(x: 0, y: 0, width: 48, height: 48).fill()
    image.draw(in: NSRect(x: 0, y: 0, width: 48, height: 48))
    NSGraphicsContext.restoreGraphicsState()
    try bitmap.representation(using: .png, properties: [:])!.write(to: output.appendingPathComponent(id + ".png"))
    var pixels = Data()
    for y in 0..<48 { for x in 0..<48 {
        let c = bitmap.colorAt(x: x, y: y)!.usingColorSpace(.deviceRGB)!
        let r = UInt16((c.redComponent * 255).rounded()), g = UInt16((c.greenComponent * 255).rounded()), b = UInt16((c.blueComponent * 255).rounded())
        let value = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
        pixels.append(UInt8(value & 255)); pixels.append(UInt8(value >> 8))
    } }
    try pixels.write(to: output.appendingPathComponent(id + ".rgb565"))
}
