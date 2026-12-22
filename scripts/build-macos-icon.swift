import AppKit

let files = FileManager.default
let repository = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()
let icons = repository.appendingPathComponent("icon/vesper")
let iconset = files.temporaryDirectory.appendingPathComponent("\(UUID().uuidString).iconset")
try files.createDirectory(at: iconset, withIntermediateDirectories: false)
defer { try? files.removeItem(at: iconset) }

guard let artwork = NSImage(contentsOf: icons.appendingPathComponent("vesper.png")) else {
    fatalError("Cannot load Vesper artwork")
}

for (points, inset) in [(16, 1), (32, 3), (128, 12), (256, 25), (512, 50)] {
    for scale in [1, 2] {
        let pixels = points * scale
        let margin = CGFloat(inset * scale)
        let bounds = CGRect(x: 0, y: 0, width: pixels, height: pixels)
        guard let bitmap = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: pixels, pixelsHigh: pixels,
            bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
            colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0),
            let context = NSGraphicsContext(bitmapImageRep: bitmap) else {
            fatalError("Cannot allocate \(pixels) px icon")
        }
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = context
        context.cgContext.clear(bounds)
        context.imageInterpolation = .high
        artwork.draw(in: bounds.insetBy(dx: margin, dy: margin))
        NSGraphicsContext.restoreGraphicsState()
        let suffix = scale == 2 ? "@2x" : ""
        let filename = "icon_\(points)x\(points)\(suffix).png"
        guard let data = bitmap.representation(using: .png, properties: [:]) else {
            fatalError("Cannot encode \(filename)")
        }
        try data.write(to: iconset.appendingPathComponent(filename))
    }
}

let compiler = try Process.run(URL(fileURLWithPath: "/usr/bin/iconutil"), arguments: [
    "--convert", "icns", "--output", icons.appendingPathComponent("app_icon.icns").path, iconset.path
])
compiler.waitUntilExit()
exit(compiler.terminationStatus)
