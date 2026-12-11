import AppKit

// Asset compilation only: the generated mascot is preserved without redrawing it.
let directory = CommandLine.arguments[1]
let source = URL(fileURLWithPath: #filePath).deletingLastPathComponent().appendingPathComponent("Assets/deckmate-mascot-3d-v2.png")
guard let mascot = NSImage(contentsOf: source) else { fatalError("Missing approved DeckMate mascot") }
try FileManager.default.createDirectory(atPath: directory, withIntermediateDirectories: true)
for size in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let pixels = size * scale
        let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: pixels, pixelsHigh: pixels, bitsPerSample: 8,
            samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
        NSGraphicsContext.saveGraphicsState(); NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: bitmap)
        let context = NSGraphicsContext.current!.cgContext
        context.scaleBy(x: CGFloat(pixels) / 1024, y: CGFloat(pixels) / 1024)
        let tile = NSBezierPath(roundedRect: NSRect(x: 96, y: 96, width: 832, height: 832), xRadius: 184, yRadius: 184)
        NSGraphicsContext.saveGraphicsState()
        let shadow = NSShadow(); shadow.shadowColor = NSColor.black.withAlphaComponent(0.16)
        shadow.shadowOffset = NSSize(width: 0, height: -12); shadow.shadowBlurRadius = 22; shadow.set()
        NSColor.white.setFill(); tile.fill()
        NSGraphicsContext.restoreGraphicsState()
        NSGradient(starting: NSColor(calibratedWhite: 1, alpha: 1), ending: NSColor(calibratedWhite: 0.94, alpha: 1))!.draw(in: tile, angle: -90)
        mascot.draw(in: NSRect(x: 116, y: 116, width: 792, height: 792), from: .zero, operation: .sourceOver, fraction: 1)
        NSColor.black.withAlphaComponent(0.07).setStroke(); tile.lineWidth = 1.5; tile.stroke()
        NSGraphicsContext.restoreGraphicsState()
        let name = "icon_\(size)x\(size)\(scale == 2 ? "@2x" : "").png"
        try bitmap.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: directory).appendingPathComponent(name))
    }
}
