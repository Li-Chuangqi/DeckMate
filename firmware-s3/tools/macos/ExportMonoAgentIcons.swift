// Build monochrome LVGL masks from the existing app-icon source assets.
import AppKit
import Foundation

let input = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
let output = URL(fileURLWithPath: CommandLine.arguments[2], isDirectory: true)
let inverse = CommandLine.arguments.dropFirst(3).contains("--inverse")
try FileManager.default.createDirectory(at: output, withIntermediateDirectories: true)
let names = ["codex", "workbuddy", "grok", "dsh", "muse", "claude"]
func clamp(_ v: Double) -> Double { min(1, max(0, v)) }
for name in names {
    let image = NSImage(contentsOf: input.appendingPathComponent(name + ".png"))!
    let source = NSBitmapImageRep(data: image.tiffRepresentation!)!
    let w = source.pixelsWide, h = source.pixelsHigh
    var mask = [Double](repeating: 0, count: w * h)
    for y in 0..<h { for x in 0..<w {
        let c = source.colorAt(x: x, y: y)!.usingColorSpace(.deviceRGB)!
        let r = c.redComponent * 255, g = c.greenComponent * 255, b = c.blueComponent * 255
        let light = min(r, min(g, b))
        let value: Double
        switch name {
        case "codex": value = (light - 200) / 45
        case "workbuddy": value = (light - 150) / 85
        case "grok": value = (light - 100) / 130
        case "dsh": value = (light - 110) / 105
        case "muse": value = (b - r - 25) / 120
        default: value = (light - 150) / 65
        }
        // The colored Codex badge has a small decorative glint above its prompt.
        mask[y * w + x] = name == "codex" && y < h / 3 ? 0 : clamp(value)
    } }
    let ink = mask.enumerated().filter { $0.element > 0.2 }.map { $0.offset }
    guard !ink.isEmpty else { fatalError("Missing logo mask: \(name)") }
    let left = ink.map { $0 % w }.min()!, right = ink.map { $0 % w }.max()!
    let top = ink.map { $0 / w }.min()!, bottom = ink.map { $0 / w }.max()!
    let spanX = right - left + 1, spanY = bottom - top + 1
    let fullBleed = !inverse && (name == "workbuddy" || name == "grok")
    let size = inverse ? 36 : fullBleed ? 48 : 32
    let extent = Double(fullBleed ? size : size - 2)
    let scale = fullBleed ? max(extent / Double(spanX), extent / Double(spanY))
        : min(extent / Double(spanX), extent / Double(spanY))
    let targetW = Double(spanX) * scale, targetH = Double(spanY) * scale
    let offsetX = (Double(size) - targetW) / 2, offsetY = (Double(size) - targetH) / 2
    let levels = mask.filter { $0 > 0.2 }.sorted()
    let whiteLevel = max(0.1, levels[Int(Double(levels.count - 1) * 0.9)])
    func sample(_ x: Double, _ y: Double) -> Double {
        let x0 = Int(floor(x)), y0 = Int(floor(y)), dx = x - floor(x), dy = y - floor(y)
        func at(_ a: Int, _ b: Int) -> Double { a >= 0 && a < w && b >= 0 && b < h ? mask[b * w + a] : 0 }
        return ((1-dx)*(1-dy)*at(x0,y0) + dx*(1-dy)*at(x0+1,y0)
            + (1-dx)*dy*at(x0,y0+1) + dx*dy*at(x0+1,y0+1)) / whiteLevel
    }
    var alpha = Data()
    let glyph = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: size, pixelsHigh: size,
        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
        colorSpaceName: .deviceRGB, bytesPerRow: size * 4, bitsPerPixel: 32)!
    for y in 0..<size { for x in 0..<size {
        let sx = (Double(x) + 0.5 - offsetX) / scale + Double(left) - 0.5
        let sy = (Double(y) + 0.5 - offsetY) / scale + Double(top) - 0.5
        let a = clamp(sample(sx,sy));alpha.append(UInt8((a * 255).rounded()))
        let inkColor: CGFloat = inverse ? 0 : 1
        glyph.setColor(NSColor(deviceRed: inkColor,green: inkColor,blue: inkColor,alpha: a),atX: x,y: y)
    } }
    try alpha.write(to: output.appendingPathComponent(name + ".a8"))
    let preview = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: 48, pixelsHigh: 48,
        bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
        colorSpaceName: .deviceRGB, bytesPerRow: 192, bitsPerPixel: 32)!
    NSGraphicsContext.saveGraphicsState();NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: preview)
    NSColor.black.setFill();NSRect(x: 0,y: 0,width: 48,height: 48).fill()
    NSColor(deviceWhite: 0.95, alpha: 1).setStroke()
    let frame = NSBezierPath(roundedRect: NSRect(x: 1,y: 1,width: 46,height: 46), xRadius: 9,yRadius: 9)
    frame.lineWidth = 2
    NSBezierPath(roundedRect: NSRect(x: 0,y: 0,width: 48,height: 48),xRadius: 10,yRadius: 10).addClip()
    if inverse { NSColor(deviceWhite: 0.95, alpha: 1).setFill();NSRect(x: 0,y: 0,width: 48,height: 48).fill() }
    let glyphImage = NSImage(size: NSSize(width: size,height: size));glyphImage.addRepresentation(glyph)
    let inset = CGFloat(48 - size) / 2
    glyphImage.draw(in: NSRect(x: inset,y: inset,width: CGFloat(size),height: CGFloat(size)))
    frame.stroke()
    NSGraphicsContext.restoreGraphicsState()
    try preview.representation(using: .png, properties: [:])!.write(to: output.appendingPathComponent(name + ".png"))
}
