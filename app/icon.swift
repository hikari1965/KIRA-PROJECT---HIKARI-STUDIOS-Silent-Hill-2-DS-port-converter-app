// draws the app's own icon: a plain DS card with an empty label (nothing of a game). usage: swift icon.swift OUT.iconset
import AppKit
let out = CommandLine.arguments[1]; try? FileManager.default.createDirectory(atPath: out, withIntermediateDirectories: true)
for (n, s) in [("16x16", 16), ("16x16@2x", 32), ("32x32", 32), ("32x32@2x", 64), ("128x128", 128), ("128x128@2x", 256), ("256x256", 256), ("256x256@2x", 512), ("512x512", 512), ("512x512@2x", 1024)] {
    let b = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: s, pixelsHigh: s, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState(); NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: b); let k = CGFloat(s) / 1024; let t = NSAffineTransform(); t.scale(by: k); t.concat()
    let bg = NSBezierPath(roundedRect: NSRect(x: 100, y: 100, width: 824, height: 824), xRadius: 185, yRadius: 185); NSGradient(starting: NSColor(white: 0.86, alpha: 1), ending: NSColor(white: 0.62, alpha: 1))!.draw(in: bg, angle: -90)
    let c = NSBezierPath(); c.move(to: NSPoint(x: 290, y: 250)); c.line(to: NSPoint(x: 734, y: 250)); c.line(to: NSPoint(x: 734, y: 730)); c.line(to: NSPoint(x: 690, y: 774)); c.line(to: NSPoint(x: 290, y: 774)); c.close(); c.lineJoinStyle = .round; c.lineWidth = 36
    NSColor(white: 0.2, alpha: 1).set(); c.fill(); c.stroke(); NSColor(white: 0.94, alpha: 1).set(); NSBezierPath(roundedRect: NSRect(x: 332, y: 372, width: 360, height: 350), xRadius: 22, yRadius: 22).fill()
    NSColor(calibratedRed: 0.55, green: 0.08, blue: 0.08, alpha: 1).set(); NSBezierPath(ovalIn: NSRect(x: 440, y: 475, width: 144, height: 144)).fill()
    NSColor(white: 0.36, alpha: 1).set(); for i in 0..<7 { NSRect(x: 332 + i * 53, y: 268, width: 38, height: 62).fill() }
    NSGraphicsContext.restoreGraphicsState(); try! b.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: "\(out)/icon_\(n).png"))
}
