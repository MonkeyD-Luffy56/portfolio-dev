import AVFoundation
import Combine
import SwiftUI
import UIKit

let THEMES: [(String, Color, UIColor)] = [
    ("Amber", Color(red: 1, green: 0.647, blue: 0.118), UIColor(red: 1, green: 0.647, blue: 0.118, alpha: 1)),
    ("Blue",  Color(red: 0.235, green: 0.667, blue: 1), UIColor(red: 0.235, green: 0.667, blue: 1, alpha: 1)),
    ("Coral", Color(red: 1, green: 0.431, blue: 0.353), UIColor(red: 1, green: 0.431, blue: 0.353, alpha: 1)),
    ("Lilac", Color(red: 0.784, green: 0.588, blue: 1), UIColor(red: 0.784, green: 0.588, blue: 1, alpha: 1)),
    ("Green", Color(red: 0.471, green: 0.941, blue: 0.549), UIColor(red: 0.471, green: 0.941, blue: 0.549, alpha: 1)),
]
let SCARED_COLORS: [Color] = [Color(red: 0.667, green: 0.824, blue: 1), Color(red: 1, green: 0.941, blue: 0.588),
                              Color(red: 0.627, green: 0.941, blue: 1), Color(red: 0.706, green: 1, blue: 0.824),
                              Color(red: 0.882, green: 0.745, blue: 1)]
let MOOD_NAMES = ["Normal", "Happy", "Love", "Sleepy", "Hot", "Cold", "Surprised", "Dizzy", "Confused",
                  "Scared", "Hiding", "Bored", "Listening"]

struct ChatLine: Identifiable { let id = UUID(); let kind: String; let text: String }

/// Everything the app knows and does, shared by the screen.
final class AppModel: ObservableObject {
    let chatURL = URL(string: "https://tanmay-shivsharan.vercel.app/api/chat")!
    let ble = BLE.shared
    lazy var motion = Motion { [weak self] in self?.send($0) }
    lazy var mic = Mic(send: { [weak self] in self?.send($0) }, onLevel: { [weak self] lv in self?.micLevel = lv })
    lazy var face = FaceFollow { [weak self] in self?.send($0) }
    private let speech = AVSpeechSynthesizer()

    @Published var mood = 0
    @Published var theme = UserDefaults.standard.integer(forKey: "theme")
    @Published var tempText = "–"
    @Published var clockText = "–"
    @Published var muted = false
    @Published var chat: [ChatLine] = [ChatLine(kind: "hint", text: "Say hi. Replies show on its screen and set its mood.")]
    @Published var thinking = false
    @Published var subtitle = ""
    @Published var micLevel: Float = 0
    @Published var picNote = "Pick a photo, crop it, then send. It takes about 5–10 s to appear."
    @Published var picProgress = 0.0
    @Published var sendingPic = false
    @Published var pass = UserDefaults.standard.string(forKey: "pass") ?? ""
    var speakOut = true
    private var history: [(String, String)] = []
    private var tempForChat = "", timeForChat = ""
    private var pending = 0

    init() {
        ble.onStatus = { [weak self] s in self?.onStatus(s) }
        bleWatch = ble.$connected.sink { [weak self] on in if on { self?.send("T\(Self.localSeconds())") } }
    }
    private var bleWatch: Any?

    static func localSeconds() -> Int {
        let now = Date(); return Int(now.timeIntervalSince1970) + TimeZone.current.secondsFromGMT(for: now)
    }

    private func onStatus(_ s: String) {
        let p = s.split(separator: ",").compactMap { Int($0.trimmingCharacters(in: .whitespaces)) }
        guard p.count >= 5 else { return }
        mood = p[0]; muted = p[3] == 1
        if p[1] != theme, p[1] >= 0, p[1] < THEMES.count { theme = p[1]; UserDefaults.standard.set(theme, forKey: "theme") }
        if p[2] <= -9000 { tempText = "–"; tempForChat = "" }
        else { tempText = String(format: "%.1f°", Double(p[2]) / 10); tempForChat = String(format: "%.1f C", Double(p[2]) / 10) }
        let h = p[4] / 60, m = p[4] % 60
        clockText = String(format: "%d:%02d", h % 12 == 0 ? 12 : h % 12, m)
        timeForChat = clockText + (h < 12 ? " AM" : " PM")
    }

    /// Fire-and-forget command; sensor updates are dropped while busy or while a photo is going over.
    func send(_ cmd: String) {
        guard ble.connected, let first = cmd.first else { return }
        if sendingPic && "LVNSF".contains(first) { return }
        if first == "L" && pending > 2 { return }
        pending += 1
        Task { await ble.command(cmd); await MainActor.run { self.pending -= 1 } }
    }

    func setTheme(_ i: Int) { theme = i; UserDefaults.standard.set(i, forKey: "theme"); send("C\(i)") }
    func savePass(_ p: String) { pass = p; UserDefaults.standard.set(p, forKey: "pass"); chat.append(ChatLine(kind: "hint", text: "Passcode saved.")) }

    // MARK: chat
    func ask(_ text: String) {
        guard !pass.isEmpty else { chat.append(ChatLine(kind: "err", text: "Enter your passcode first.")); return }
        chat.append(ChatLine(kind: "me", text: text)); thinking = true; send("M6")
        var ctx: [String: String] = ["mood": MOOD_NAMES.indices.contains(mood) ? MOOD_NAMES[mood] : "Normal"]
        ctx["time"] = timeForChat.isEmpty ? DateFormatter.localizedString(from: Date(), dateStyle: .none, timeStyle: .short) : timeForChat
        if !tempForChat.isEmpty { ctx["temp"] = tempForChat }
        let body: [String: Any] = ["pass": pass, "message": text, "context": ctx,
                                   "history": history.map { ["role": $0.0, "text": $0.1] }]
        var req = URLRequest(url: chatURL); req.httpMethod = "POST"; req.timeoutInterval = 30
        req.setValue("application/json", forHTTPHeaderField: "Content-Type")
        req.httpBody = try? JSONSerialization.data(withJSONObject: body)
        URLSession.shared.dataTask(with: req) { data, resp, err in
            let code = (resp as? HTTPURLResponse)?.statusCode ?? -1
            let j = (data.flatMap { try? JSONSerialization.jsonObject(with: $0) } as? [String: Any]) ?? [:]
            DispatchQueue.main.async {
                self.thinking = false
                if err != nil || code == -1 { self.chat.append(ChatLine(kind: "err", text: "No internet connection.")); self.send("M0"); return }
                if code == 401 { self.pass = ""; UserDefaults.standard.removeObject(forKey: "pass")
                    self.chat.append(ChatLine(kind: "err", text: "Wrong passcode, try again.")); self.send("M0"); return }
                if code != 200 { self.chat.append(ChatLine(kind: "err", text: j["error"] as? String ?? "The chat server did not answer.")); self.send("M0"); return }
                let reply = j["text"] as? String ?? "...", m = j["mood"] as? String ?? "normal"
                self.history.append(("user", text)); self.history.append(("model", "[\(m)] \(reply)"))
                if self.history.count > 10 { self.history.removeFirst(self.history.count - 10) }
                self.chat.append(ChatLine(kind: "bot", text: reply))
                self.toScreen(reply)
                let idx = ["normal", "happy", "love", "surprised", "dizzy", "sleepy", "confused"].firstIndex(of: m) ?? 0
                self.send("M\(idx)")
                if self.speakOut {
                    let u = AVSpeechUtterance(string: reply); u.pitchMultiplier = 1.6; u.rate = 0.52
                    self.speech.stopSpeaking(at: .immediate); self.speech.speak(u)
                }
            }
        }.resume()
    }

    /// The reply as typed subtitles on the mascot (plain letters only, 70 characters max).
    private func toScreen(_ t0: String) {
        var t = t0.replacingOccurrences(of: "\u{2018}", with: "'").replacingOccurrences(of: "\u{2019}", with: "'")
            .replacingOccurrences(of: "\u{201C}", with: "\"").replacingOccurrences(of: "\u{201D}", with: "\"")
            .replacingOccurrences(of: "\u{2014}", with: "-").replacingOccurrences(of: "\u{2013}", with: "-")
        t = String(t.unicodeScalars.filter { $0.value >= 0x20 && $0.value <= 0x7e }).trimmingCharacters(in: .whitespaces)
        if t.count > 70 { t = String(t.prefix(67)).trimmingCharacters(in: .whitespaces) + "..." }
        subtitle = t
        Task {
            await ble.command("X", response: true)
            var i = t.startIndex
            while i < t.endIndex { let j = t.index(i, offsetBy: 19, limitedBy: t.endIndex) ?? t.endIndex
                await ble.command("W" + t[i..<j], response: true); i = j }
            await ble.command("Y", response: true)
        }
    }

    // MARK: photo
    func sendPhoto(_ bytes: Data) {
        guard ble.connected, ble.hasPictures else { picNote = "Connect to the mascot first (and upload the newest sketch)."; return }
        guard !sendingPic else { picNote = "Still sending the last photo…"; return }
        sendingPic = true; picNote = "Sending photo…"; picProgress = 0
        let t0 = Date()
        Task {
            var ok = await ble.command("K", response: true)
            if ok { ok = await ble.command("I120,120,0,2,1", response: true) }
            var i = 0, size = ble.chunk
            while ok && i < bytes.count {
                let part = bytes.subdata(in: i..<min(bytes.count, i + size))
                var sent = await ble.pictureBytes(part)
                if !sent { sent = await ble.pictureBytes(part) }                  // one retry
                if !sent && size > 20 { size = 20; continue }                       // link only takes small pieces
                ok = sent
                if ok { i += part.count; let p = Double(i) / Double(bytes.count); await MainActor.run { self.picProgress = p } }
            }
            await MainActor.run {
                self.sendingPic = false
                self.picNote = ok ? String(format: "Shown in %.1f s. It stays for a minute.", Date().timeIntervalSince(t0))
                                  : "The mascot stopped answering. Tap Disconnect, then Connect again."
            }
        }
    }
}
