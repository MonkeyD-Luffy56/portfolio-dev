import AVFoundation
import CoreMotion
import Foundation
import Vision

/// Tilt -> "L x,y" (eyes follow the phone), shake -> "S".
final class Motion {
    private let mm = CMMotionManager()
    private let send: (String) -> Void
    private var base: Double?
    private var lastMsg = "", lastAt = Date.distantPast, lastShake = Date.distantPast
    var tilt = false { didSet { base = nil; update() } }
    var shake = false { didSet { update() } }

    init(send: @escaping (String) -> Void) { self.send = send }

    private func update() {
        mm.stopDeviceMotionUpdates()
        guard tilt || shake, mm.isDeviceMotionAvailable else { return }
        mm.deviceMotionUpdateInterval = 1.0 / 30
        mm.startDeviceMotionUpdates(to: .main) { [weak self] m, _ in
            guard let self, let m else { return }
            let now = Date()
            if self.tilt {
                // same maths as the Android app (gravity flipped to point up)
                let gx = -m.gravity.x, gy = -m.gravity.y, gz = -m.gravity.z
                let side = atan2(gx, gz) * 180 / .pi
                let front = atan2(gy, gz) * 180 / .pi
                if self.base == nil { self.base = front }                    // the starting position is the middle
                let x = max(-10, min(10, Int((-side / 3).rounded())))
                let y = max(-6, min(6, Int(((self.base! - front) / 4).rounded())))
                let msg = "L\(x),\(y)"
                let dt = now.timeIntervalSince(self.lastAt)
                if (msg != self.lastMsg && dt > 0.12) || dt > 1 { self.lastMsg = msg; self.lastAt = now; self.send(msg) }
            }
            if self.shake {
                let a = m.userAcceleration
                let g = sqrt(a.x * a.x + a.y * a.y + a.z * a.z) * 9.81
                if g > 18 && now.timeIntervalSince(self.lastShake) > 3 { self.lastShake = now; self.send("S") }
            }
        }
    }
    func stop() { tilt = false; shake = false }
}

/// Microphone: sharp clap -> "N"; talking -> "V1".."V9" while you talk, "V0" when you stop.
final class Mic {
    private let engine = AVAudioEngine()
    private let send: (String) -> Void
    private let onLevel: (Float) -> Void
    private var running = false
    private var speaking = false
    private var avg = 0.0, floorLevel = 0.01
    private var lastClap = 0.0, voiceSince = 0.0, quietSince = 0.0, lastVt = 0.0
    private var lastV = 0
    var clap = false { didSet { update() } }
    var talk = false { didSet { if !talk && speaking { speaking = false; send("V0") }; update() } }

    init(send: @escaping (String) -> Void, onLevel: @escaping (Float) -> Void) { self.send = send; self.onLevel = onLevel }

    private func update() {
        if (clap || talk) && !running { start() }
        else if !clap && !talk && running { engine.inputNode.removeTap(onBus: 0); engine.stop(); running = false; onLevel(0) }
    }

    private func start() {
        let s = AVAudioSession.sharedInstance()
        try? s.setCategory(.playAndRecord, mode: .default, options: [.defaultToSpeaker, .mixWithOthers])
        try? s.setActive(true)
        let input = engine.inputNode
        let fmt = input.outputFormat(forBus: 0)
        input.installTap(onBus: 0, bufferSize: 1024, format: fmt) { [weak self] buf, _ in
            guard let self, let ch = buf.floatChannelData?[0] else { return }
            let n = Int(buf.frameLength); if n == 0 { return }
            var sum = 0.0, zc = 0
            for i in 0..<n { let v = Double(ch[i]); sum += v * v; if i > 0 && (ch[i] >= 0) != (ch[i - 1] >= 0) { zc += 1 } }
            let rms = sqrt(sum / Double(n))
            let zcr = Double(zc) / Double(n) * fmt.sampleRate / 16000           // same scale as 16 kHz on Android
            DispatchQueue.main.async { self.process(rms: rms, zcr: zcr) }
        }
        do { try engine.start(); running = true } catch { running = false }
    }

    private func process(rms: Double, zcr: Double) {
        let now = Date().timeIntervalSince1970
        let voicey = zcr > 0.01 && zcr < 0.25
        if !speaking { floorLevel = floorLevel * 0.98 + min(rms, 0.05) * 0.02 }
        if clap && rms > 0.25 && rms > avg * 4 && !(speaking && now - voiceSince > 0.3) && now - lastClap > 2 { lastClap = now; send("N") }
        if talk {
            let loud = rms > max(0.02, floorLevel * 3) && voicey
            if loud {
                quietSince = 0; if voiceSince == 0 { voiceSince = now }
                if !speaking && now - voiceSince > 0.25 { speaking = true }
            } else {
                if quietSince == 0 { quietSince = now }
                if !speaking && now - quietSince > 0.2 { voiceSince = 0 }
                if speaking && now - quietSince > 0.6 { speaking = false; voiceSince = 0; lastV = 0; send("V0") }
            }
            if speaking {
                let lv = max(1, min(9, Int((rms * 60).rounded())))
                if (lv != lastV && now - lastVt > 0.15) || now - lastVt > 0.4 { lastV = lv; lastVt = now; send("V\(lv)") }
            }
        }
        avg = avg * 0.95 + rms * 0.05
        onLevel(Float(min(1, rms * 4)))
    }
    func stop() { clap = false; talk = false }
}

/// Front camera + Apple's on-phone face finder: eyes follow your face, "F1"/"F0" when you appear/leave.
final class FaceFollow: NSObject, AVCaptureVideoDataOutputSampleBufferDelegate {
    let session = AVCaptureSession()
    private let send: (String) -> Void
    private let videoQueue = DispatchQueue(label: "face")
    private var seen = false, lastSeen = Date.distantPast, lastSend = Date.distantPast
    private var configured = false

    init(send: @escaping (String) -> Void) { self.send = send }

    func start() {
        if !configured {
            session.sessionPreset = .vga640x480
            guard let cam = AVCaptureDevice.default(.builtInWideAngleCamera, for: .video, position: .front),
                  let input = try? AVCaptureDeviceInput(device: cam), session.canAddInput(input) else { return }
            session.addInput(input)
            let out = AVCaptureVideoDataOutput()
            out.alwaysDiscardsLateVideoFrames = true
            out.setSampleBufferDelegate(self, queue: videoQueue)
            if session.canAddOutput(out) { session.addOutput(out) }
            configured = true
        }
        videoQueue.async { self.session.startRunning() }
    }
    func stop() {
        videoQueue.async { self.session.stopRunning() }
        if seen { seen = false; send("F0") }
    }

    private var lastFrame = Date.distantPast
    func captureOutput(_ output: AVCaptureOutput, didOutput sb: CMSampleBuffer, from connection: AVCaptureConnection) {
        let now = Date()
        guard now.timeIntervalSince(lastFrame) > 0.12, let px = CMSampleBufferGetImageBuffer(sb) else { return }
        lastFrame = now
        let req = VNDetectFaceRectanglesRequest()
        // .leftMirrored = upright portrait, mirrored like a selfie
        try? VNImageRequestHandler(cvPixelBuffer: px, orientation: .leftMirrored).perform([req])
        let face = (req.results ?? []).max { $0.boundingBox.width < $1.boundingBox.width }
        DispatchQueue.main.async {
            if let f = face {
                let cx = f.boundingBox.midX, cy = 1 - f.boundingBox.midY          // Vision's y starts at the bottom
                let x = max(-10, min(10, Int(((cx - 0.5) * 24).rounded())))
                let y = max(-6, min(6, Int(((cy - 0.45) * 16).rounded())))
                if now.timeIntervalSince(self.lastSend) > 0.12 { self.lastSend = now; self.send("L\(x),\(y)") }
                self.lastSeen = now
                if !self.seen { self.seen = true; self.send("F1") }
            } else if self.seen && now.timeIntervalSince(self.lastSeen) > 3 {
                self.seen = false; self.send("F0")
            }
        }
    }
}
