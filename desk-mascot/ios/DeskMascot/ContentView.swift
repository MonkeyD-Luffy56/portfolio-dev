import AVFoundation
import PhotosUI
import SwiftUI

@main
struct DeskMascotApp: App {
    @StateObject private var model = AppModel()
    var body: some Scene {
        WindowGroup {
            ContentView().environmentObject(model).preferredColorScheme(.dark)
                .onAppear { UIApplication.shared.isIdleTimerDisabled = true }     // keep the screen on
        }
    }
}

private let BG = Color(red: 0.035, green: 0.035, blue: 0.043)
private let CARD = Color(red: 0.086, green: 0.086, blue: 0.102)
private let MUTE = Color(red: 0.6, green: 0.6, blue: 0.64)

struct CardButton: View {
    let title: String; var accent: Color? = nil; let action: () -> Void
    var body: some View {
        Button(action: action) {
            Text(title).font(.system(size: 15, weight: .semibold)).frame(maxWidth: .infinity, minHeight: 50)
                .foregroundColor(accent == nil ? .white : Color(white: 0.07))
                .background(accent ?? CARD).clipShape(RoundedRectangle(cornerRadius: 14))
                .overlay(RoundedRectangle(cornerRadius: 14).stroke(Color.white.opacity(accent == nil ? 0.1 : 0), lineWidth: 1))
        }.buttonStyle(.plain)
    }
}

struct ToggleRow: View {
    let title: String; let sub: String; @Binding var on: Bool
    var body: some View {
        Toggle(isOn: $on) {
            VStack(alignment: .leading, spacing: 2) {
                Text(title).font(.system(size: 16, weight: .semibold))
                Text(sub).font(.system(size: 13)).foregroundColor(MUTE)
            }
        }.padding(14).background(CARD).clipShape(RoundedRectangle(cornerRadius: 14))
    }
}

struct ContentView: View {
    @EnvironmentObject var m: AppModel
    @ObservedObject private var bleState: BLE
    @StateObject private var crop = CropState()
    @State private var question = ""
    @State private var passInput = ""
    @State private var tilt = false, shake = false, clap = false, talk = false, camera = false, speak = true
    @State private var photoItem: PhotosPickerItem?

    init() { _bleState = ObservedObject(wrappedValue: BLE.shared) }

    var accent: Color { THEMES[m.theme].1 }

    func heading(_ s: String) -> some View {
        Text(s).font(.system(size: 13, weight: .semibold)).foregroundColor(MUTE).frame(maxWidth: .infinity, alignment: .leading).padding(.top, 22)
    }

    var body: some View {
        ScrollView {
            VStack(spacing: 8) {
                // header + face
                VStack(alignment: .leading, spacing: 2) {
                    Text("DeskMascot").font(.system(size: 26, weight: .bold))
                    HStack(spacing: 6) {
                        Circle().fill(bleState.connected ? Color.green : Color.gray).frame(width: 10, height: 10)
                        Text(bleState.stateText).font(.system(size: 14)).foregroundColor(MUTE)
                    }
                }.frame(maxWidth: .infinity, alignment: .leading)
                FaceView(mood: m.mood, theme: m.theme, subtitle: m.subtitle).frame(width: 240, height: 240).padding(.vertical, 6)
                HStack(spacing: 8) {
                    stat(m.mood < MOOD_NAMES.count ? MOOD_NAMES[m.mood] : "–", "mood")
                    stat(m.tempText, "room")
                    stat(m.clockText, "its clock")
                }
                CardButton(title: bleState.connected ? "Disconnect" : "Connect", accent: bleState.connected ? nil : accent) { m.ble.connect() }
                    .padding(.top, 6)

                // chat
                heading("Chat with it")
                VStack(spacing: 8) {
                    ForEach(m.chat.suffix(30)) { line in bubble(line) }
                    if m.thinking { Text("thinking…").font(.system(size: 13)).foregroundColor(MUTE) }
                    if m.pass.isEmpty {
                        HStack {
                            SecureField("Passcode (MASCOT_PASS)", text: $passInput).padding(12).background(Color.black.opacity(0.4)).clipShape(RoundedRectangle(cornerRadius: 12))
                            CardButton(title: "Save") { let p = passInput.trimmingCharacters(in: .whitespaces); if !p.isEmpty { m.savePass(p); passInput = "" } }.frame(width: 90)
                        }
                    }
                    HStack {
                        TextField("Talk to DeskMascot…", text: $question).padding(12).background(Color.black.opacity(0.4))
                            .clipShape(RoundedRectangle(cornerRadius: 12)).submitLabel(.send).onSubmit(askNow)
                        CardButton(title: "Send", accent: accent, action: askNow).frame(width: 90)
                    }
                    Toggle("Read replies out loud", isOn: $speak).font(.system(size: 15, weight: .semibold))
                        .onChange(of: speak) { m.speakOut = $0 }
                }.padding(10).background(CARD).clipShape(RoundedRectangle(cornerRadius: 16))

                // sensors
                heading("Phone sensors")
                ToggleRow(title: "Tilt to look", sub: "Eyes follow your phone", on: $tilt).onChange(of: tilt) { m.motion.tilt = $0 }
                ToggleRow(title: "Shake for dizzy", sub: "Give the phone a good shake", on: $shake).onChange(of: shake) { m.motion.shake = $0 }
                ToggleRow(title: "Clap to surprise", sub: "A sharp clap or bang", on: $clap).onChange(of: clap) { v in
                    askMic(v) { m.mic.clap = $0; if !$0 { clap = false } } }
                ToggleRow(title: "Talk to it", sub: "Eyes widen while you talk, it chirps back", on: $talk).onChange(of: talk) { v in
                    askMic(v) { m.mic.talk = $0; if !$0 { talk = false } } }
                ProgressView(value: Double(m.micLevel)).tint(accent)
                ToggleRow(title: "Camera: watch me", sub: "Eyes follow your face, it says hi when you come back", on: $camera)
                    .onChange(of: camera) { on in
                        if !on { m.face.stop(); return }
                        AVCaptureDevice.requestAccess(for: .video) { ok in DispatchQueue.main.async { if ok { m.face.start() } else { camera = false } } }
                    }
                if camera { CameraPreview(session: m.face.session).frame(height: 180).clipShape(RoundedRectangle(cornerRadius: 12)) }

                // moods
                heading("Mood")
                let moods = ["Normal", "Happy", "Love", "Surprised", "Dizzy", "Sleepy", "Confused"]
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: 3), spacing: 8) {
                    ForEach(0..<moods.count, id: \.self) { i in CardButton(title: moods[i]) { m.send("M\(i)") } }
                }
                HStack(spacing: 8) { CardButton(title: "Pet it") { m.send("P") }; CardButton(title: m.muted ? "Sound on" : "Mute") { m.muted.toggle(); m.send(m.muted ? "Q1" : "Q0") } }
                HStack(spacing: 8) { CardButton(title: "Show time") { m.send("D0") }; CardButton(title: "Show date") { m.send("D1") } }

                // photo
                heading("Show a photo")
                PhotosPicker(selection: $photoItem, matching: .images) {
                    Text("Choose a photo").font(.system(size: 15, weight: .semibold)).frame(maxWidth: .infinity, minHeight: 50)
                        .foregroundColor(.white).background(CARD).clipShape(RoundedRectangle(cornerRadius: 14))
                }
                .onChange(of: photoItem) { item in
                    guard let item else { return }
                    Task {
                        if let d = try? await item.loadTransferable(type: Data.self), let img = UIImage(data: d) {
                            await MainActor.run { crop.reset(img); m.picNote = "Drag to move, pinch to zoom. The circle is what the eye shows." }
                        } else { await MainActor.run { m.picNote = "That photo could not be opened." } }
                    }
                }
                if crop.image != nil {
                    CropView(st: crop).padding(.horizontal, 20)
                    HStack(spacing: 8) {
                        CardButton(title: "Cancel") { crop.reset(nil); photoItem = nil; m.picNote = "Pick a photo, crop it, then send." }
                        CardButton(title: "Send to mascot", accent: accent) { if let b = crop.crop565() { m.sendPhoto(b) } }
                    }
                }
                ProgressView(value: m.picProgress).tint(accent)
                Text(m.picNote).font(.system(size: 13)).foregroundColor(MUTE).frame(maxWidth: .infinity, alignment: .leading)
                CardButton(title: "Back to eyes") { m.send("K"); m.picNote = "Back to eyes." }

                // colours
                heading("Eye colour")
                HStack(spacing: 10) {
                    ForEach(0..<THEMES.count, id: \.self) { i in
                        Circle().fill(THEMES[i].1).frame(height: 54)
                            .overlay(Circle().stroke(Color.white, lineWidth: m.theme == i ? 3 : 0))
                            .onTapGesture { m.setTheme(i) }.accessibilityLabel(THEMES[i].0)
                    }
                }
                CardButton(title: "Set its clock to my phone's time") { m.send("T\(AppModel.localSeconds())") }.padding(.top, 14)
                Text("The clock is also set automatically each time you connect.").font(.system(size: 13)).foregroundColor(MUTE)
                    .frame(maxWidth: .infinity, alignment: .leading)
            }
            .padding(16)
        }
        .background(BG.ignoresSafeArea())
        .tint(accent)
    }

    private func stat(_ v: String, _ label: String) -> some View {
        VStack(spacing: 2) {
            Text(v).font(.system(size: 18, weight: .bold)).lineLimit(1).minimumScaleFactor(0.6)
            Text(label).font(.system(size: 13)).foregroundColor(MUTE)
        }.frame(maxWidth: .infinity).padding(.vertical, 10).background(CARD).clipShape(RoundedRectangle(cornerRadius: 14))
    }

    @ViewBuilder private func bubble(_ l: ChatLine) -> some View {
        switch l.kind {
        case "me": Text(l.text).padding(.horizontal, 12).padding(.vertical, 8).foregroundColor(Color(white: 0.07)).background(accent)
                .clipShape(RoundedRectangle(cornerRadius: 14)).frame(maxWidth: .infinity, alignment: .trailing)
        case "bot": Text(l.text).padding(.horizontal, 12).padding(.vertical, 8).background(Color(white: 0.15))
                .clipShape(RoundedRectangle(cornerRadius: 14)).frame(maxWidth: .infinity, alignment: .leading)
        case "err": Text(l.text).font(.system(size: 13)).foregroundColor(Color(red: 1, green: 0.6, blue: 0.54))
        default: Text(l.text).font(.system(size: 13)).foregroundColor(MUTE).multilineTextAlignment(.center)
        }
    }

    private func askNow() {
        let t = question.trimmingCharacters(in: .whitespaces); guard !t.isEmpty else { return }
        question = ""; m.ask(t)
    }

    private func askMic(_ on: Bool, _ apply: @escaping (Bool) -> Void) {
        if !on { apply(false); return }
        AVAudioSession.sharedInstance().requestRecordPermission { ok in DispatchQueue.main.async { apply(ok) } }
    }
}
