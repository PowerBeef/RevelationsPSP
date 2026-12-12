// macOS 15+. Record only the named Azahar game window. No display or microphone fallback.
import Foundation
import AppKit
import ScreenCaptureKit
import AVFoundation

final class Session: NSObject, SCRecordingOutputDelegate, SCStreamDelegate {
    func recordingOutputDidStartRecording(_ output: SCRecordingOutput) {
        print("Recording started", Date().timeIntervalSince1970)
        fflush(stdout)
    }
    func recordingOutputDidFinishRecording(_ output: SCRecordingOutput) {
        print("Recording finalized", output.recordedDuration.seconds, "seconds", output.recordedFileSize, "bytes")
        exit(0)
    }
    func recordingOutput(_ output: SCRecordingOutput, didFailWithError error: Error) {
        print("Recording failed", error)
        exit(1)
    }
    func stream(_ stream: SCStream, didStopWithError error: Error) {
        print("Stream stopped", error)
        fflush(stdout)
    }
}

@main
struct Record {
    static func main() async throws {
        _ = NSApplication.shared
        let args = CommandLine.arguments
        guard args.count == 2, args[1].hasSuffix(".mp4"),
              !FileManager.default.fileExists(atPath: args[1]),
              !FileManager.default.fileExists(atPath: args[1]+".stop") else {
            print("Supply a new .mp4 path and create its .mp4.stop file to finish")
            exit(1)
        }
        let windows = try await SCShareableContent.excludingDesktopWindows(true, onScreenWindowsOnly: true).windows
        let matches = windows.filter {
            $0.owningApplication?.bundleIdentifier == "org.azahar-emu.azahar" &&
            $0.title?.contains("RESIDENT EVIL REVELATIONS") == true && $0.windowLayer == 0
        }
        guard matches.count == 1, let window = matches.first else {
            print("Expected exactly one Azahar game window, got", matches.count)
            exit(1)
        }
        let filter = SCContentFilter(desktopIndependentWindow: window)
        let config = SCStreamConfiguration()
        config.width = 2 * Int(filter.contentRect.width)
        config.height = 2 * Int(filter.contentRect.height)
        config.minimumFrameInterval = CMTime(value: 1, timescale: 60)
        config.showsCursor = false
        config.ignoreShadowsSingleWindow = true
        config.capturesAudio = true
        config.captureMicrophone = false
        config.queueDepth = 5
        let session = Session()
        let stream = SCStream(filter: filter, configuration: config, delegate: session)
        let settings = SCRecordingOutputConfiguration()
        settings.outputURL = URL(fileURLWithPath: args[1])
        settings.outputFileType = .mp4
        settings.videoCodecType = .h264
        let recording = SCRecordingOutput(configuration: settings, delegate: session)
        try stream.addRecordingOutput(recording)
        try await stream.startCapture()
        print("Capturing", config.width, config.height)
        fflush(stdout)
        for _ in 0..<7200 {
            if FileManager.default.fileExists(atPath: args[1]+".stop") { break }
            try await Task.sleep(for: .milliseconds(250))
        }
        try await stream.stopCapture()
        try await Task.sleep(for: .seconds(15))
        print("Missing recording completion callback")
        exit(1)
    }
}
