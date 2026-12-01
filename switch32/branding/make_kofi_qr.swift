// make_kofi_qr.swift -- data/home/kofi-qr.png: a QR code of Vista's Ko-fi page,
// for the home screen's support card (scanned with a phone; the Switch has no
// browser to open it in). Made with macOS's Core Image, then read back with
// its QR detector to check it says what it should.
//   swift switch32/branding/make_kofi_qr.swift data/home/kofi-qr.png
import CoreImage
import Foundation
import ImageIO
import UniformTypeIdentifiers

let url = "https://ko-fi.com/aks596"
let out = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "kofi-qr.png"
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
