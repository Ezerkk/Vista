// make_qr.swift -- a QR code for the home screen to show (the Switch has no
// browser: it is scanned with a phone). Made with macOS's Core Image, then
// read back with its QR detector to check it says what it should.
//   swift switch32/branding/make_qr.swift data/home/kofi-qr.png https://ko-fi.com/aks796
//   swift switch32/branding/make_qr.swift data/home/discord-qr.png https://discord.gg/aZfS5TEeTh
import CoreImage
import Foundation
import ImageIO
import UniformTypeIdentifiers

guard CommandLine.arguments.count == 3 else {
    print("usage: make_qr.swift OUT.png URL")
    exit(2)
}
let out = CommandLine.arguments[1], url = CommandLine.arguments[2]
let filter = CIFilter(name: "CIQRCodeGenerator")!
filter.setValue(url.data(using: .utf8), forKey: "inputMessage")
filter.setValue("M", forKey: "inputCorrectionLevel")
// Whole pixels a module, no smoothing: crisp when the home screen scales it.
let modules = filter.outputImage!
let scale = CGFloat(8)
let image = modules.transformed(by: CGAffineTransform(scaleX: scale, y: scale)).samplingNearest()
let context = CIContext()
let cg = context.createCGImage(image, from: image.extent)!
let dest = CGImageDestinationCreateWithURL(URL(fileURLWithPath: out) as CFURL, UTType.png.identifier as CFString, 1, nil)!
CGImageDestinationAddImage(dest, cg, nil)
CGImageDestinationFinalize(dest)
// Read it back.
let detector = CIDetector(ofType: CIDetectorTypeQRCode, context: context, options: [CIDetectorAccuracy: CIDetectorAccuracyHigh])!
let read = detector.features(in: CIImage(cgImage: cg)).compactMap { ($0 as? CIQRCodeFeature)?.messageString }
print("\(out): \(cg.width)x\(cg.height), \(Int(modules.extent.width)) modules with margin, reads \(read)")
if read != [url] { exit(1) }
