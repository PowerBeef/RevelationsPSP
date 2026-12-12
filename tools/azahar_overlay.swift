// Read the 950 x 64 gray8 Azahar status strips supplied by the timing tool.
import Vision
import Foundation
import CoreGraphics

let w = 950, h = 64
let input = FileHandle.standardInput
let request = VNRecognizeTextRequest()
request.recognitionLevel = .accurate
request.usesLanguageCorrection = false
request.recognitionLanguages = ["en-US"]
func recognize(_ raw: Data) throws -> String {
    let image = CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 8,
        bytesPerRow: w, space: CGColorSpaceCreateDeviceGray(),
        bitmapInfo: CGBitmapInfo(rawValue: 0), provider: CGDataProvider(data: raw as CFData)!,
        decode: nil, shouldInterpolate: false, intent: .defaultIntent)!
    try VNImageRequestHandler(cgImage: image).perform([request])
    return (request.results ?? []).sorted { $0.boundingBox.minX < $1.boundingBox.minX }
        .compactMap { $0.topCandidates(1).first?.string }.joined(separator: " ")
}
while true {
    let pixels = input.readData(ofLength: w*h)
    if pixels.isEmpty { break }
    guard pixels.count == w*h else { exit(2) }
    try autoreleasepool { print(try recognize(pixels)) }
}
