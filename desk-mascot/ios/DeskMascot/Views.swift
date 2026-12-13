import AVFoundation
import SwiftUI
import UIKit

/// Round preview of the mascot's face, drawn from the mood and colour the board reports.
struct FaceView: View {
    let mood: Int
    let theme: Int
    let subtitle: String
    @State private var shown = 0

    var body: some View {
        Canvas { ctx, size in
            let k = min(size.width, size.height) / 240
            ctx.translateBy(x: (size.width - 240 * k) / 2, y: (size.height - 240 * k) / 2)
            ctx.scaleBy(x: k, y: k)
            ctx.fill(Path(ellipseIn: CGRect(x: 0, y: 0, width: 240, height: 240)), with: .color(.black))
            let col = THEMES[theme].1
            func eye(_ cx: CGFloat, _ w: CGFloat, _ h: CGFloat, _ dy: CGFloat = 0, _ c: Color? = nil) {
                let r = min(14, h / 2)
                ctx.fill(Path(roundedRect: CGRect(x: cx - w / 2, y: 115 - h / 2 + dy, width: w, height: h), cornerRadius: r), with: .color(c ?? col))
            }
            func both(_ w: CGFloat, _ h: CGFloat, _ c: Color? = nil) { eye(75, w, h, 0, c); eye(165, w, h, 0, c) }
            switch mood {
            case 1: both(64, 22)
            case 2:
                for cx in [75.0, 165.0] as [CGFloat] {
                    var p = Path(); p.move(to: CGPoint(x: cx, y: 134))
                    p.addCurve(to: CGPoint(x: cx, y: 102), control1: CGPoint(x: cx - 34, y: 112), control2: CGPoint(x: cx - 24, y: 86))
                    p.addCurve(to: CGPoint(x: cx, y: 134), control1: CGPoint(x: cx + 24, y: 86), control2: CGPoint(x: cx + 34, y: 112))
                    ctx.fill(p, with: .color(Color(red: 1, green: 0.353, blue: 0.588)))
                }
            case 3: both(58, 26); ctx.draw(Text("z Z").font(.system(size: 26, weight: .bold)).foregroundColor(col), at: CGPoint(x: 172, y: 50))
            case 6: both(66, 78)
            case 7:
                for cx in [75.0, 165.0] as [CGFloat] {
                    var a: CGFloat = 0
                    while a < 12.5 { let r = 2.6 * a
                        ctx.fill(Path(ellipseIn: CGRect(x: cx + r * cos(a) - 2.5, y: 115 + r * sin(a) - 2.5, width: 5, height: 5)), with: .color(col)); a += 0.25 }
                }
            case 8: eye(75, 56, 64); eye(165, 56, 22, -14); ctx.draw(Text("?").font(.system(size: 34, weight: .bold)).foregroundColor(col), at: CGPoint(x: 172, y: 48))
            case 9: both(44, 54, SCARED_COLORS[theme])
            case 10: both(56, 4)
            case 11: both(60, 34, col.opacity(0.7))
            case 12: eye(75, 60, 74, -4); eye(165, 60, 74, -4)
            default: both(56, 64)
            }
            if !subtitle.isEmpty && shown > 0 {
                let t = String(subtitle.prefix(shown))
                ctx.draw(Text(t).font(.system(size: 12)).foregroundColor(.white), in: CGRect(x: 30, y: 170, width: 180, height: 50))
            }
        }
        .onChange(of: subtitle) { _ in typeOut() }
    }

    private func typeOut() {                                // typed out like on the mascot
        shown = 0
        let total = subtitle.count, start = Date()
        Timer.scheduledTimer(withTimeInterval: 0.04, repeats: true) { t in
            let n = Int(Date().timeIntervalSince(start) / 0.04)
            shown = min(total, n)
            if n > total + 100 { shown = 0; t.invalidate() }
        }
    }
}

/// Photo with a round mask: drag to move, pinch to zoom. crop565() gives what the eye will show.
final class CropState: ObservableObject {
    @Published var image: UIImage?
    @Published var zoom: CGFloat = 1
    @Published var offset: CGSize = .zero
    var viewSize: CGFloat = 300

    func reset(_ img: UIImage?) { image = img; zoom = 1; offset = .zero }

    func baseScale(_ img: UIImage, _ size: CGFloat) -> CGFloat { max(size / img.size.width, size / img.size.height) }

    func clamped(_ o: CGSize, zoom z: CGFloat) -> CGSize {
        guard let img = image else { return o }
        let s = baseScale(img, viewSize) * z
        let hw = max(0, (img.size.width * s - viewSize) / 2), hh = max(0, (img.size.height * s - viewSize) / 2)
        return CGSize(width: min(hw, max(-hw, o.width)), height: min(hh, max(-hh, o.height)))
    }

    /// The crop at 120x120, as 16-bit colour bytes (high byte first), ready for the board.
    func crop565() -> Data? {
        guard let img = image else { return nil }
        let k = 120 / viewSize
        let s = baseScale(img, viewSize) * zoom * k
        let w = img.size.width * s, h = img.size.height * s
        let o = clamped(offset, zoom: zoom)
        let fmt = UIGraphicsImageRendererFormat(); fmt.scale = 1; fmt.opaque = true
        let rendered = UIGraphicsImageRenderer(size: CGSize(width: 120, height: 120), format: fmt).image { c in
            UIColor.black.setFill(); c.fill(CGRect(x: 0, y: 0, width: 120, height: 120))
            img.draw(in: CGRect(x: 60 + o.width * k - w / 2, y: 60 + o.height * k - h / 2, width: w, height: h))
        }
        guard let cg = rendered.cgImage else { return nil }
        var px = [UInt8](repeating: 0, count: 120 * 120 * 4)
        let drew = px.withUnsafeMutableBytes { buf -> Bool in
            guard let ctx = CGContext(data: buf.baseAddress, width: 120, height: 120, bitsPerComponent: 8, bytesPerRow: 480,
                                      space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else { return false }
            ctx.draw(cg, in: CGRect(x: 0, y: 0, width: 120, height: 120))
            return true
        }
        guard drew else { return nil }
        var out = Data(count: 120 * 120 * 2)
        for i in 0..<(120 * 120) {
            let r = UInt16(px[i * 4]), g = UInt16(px[i * 4 + 1]), b = UInt16(px[i * 4 + 2])
            let c = ((r & 248) << 8) | ((g & 252) << 3) | (b >> 3)
            out[i * 2] = UInt8(c >> 8); out[i * 2 + 1] = UInt8(c & 255)
        }
        return out
    }
}

struct CropView: View {
    @ObservedObject var st: CropState
    @State private var dragStart: CGSize?
    @State private var zoomStart: CGFloat?

    var body: some View {
        GeometryReader { geo in
            let size = geo.size.width
            ZStack {
                Color.black
                if let img = st.image {
                    let s = st.baseScale(img, size) * st.zoom
                    Image(uiImage: img).resizable()
                        .frame(width: img.size.width * s, height: img.size.height * s)
                        .offset(st.clamped(st.offset, zoom: st.zoom))
                }
                Rectangle().fill(Color.black.opacity(0.55))
                    .mask(ZStack { Rectangle(); Circle().padding(4).blendMode(.destinationOut) }.compositingGroup())
                Circle().stroke(Color.white.opacity(0.8), lineWidth: 2).padding(4)
            }
            .frame(width: size, height: size).clipped()
            .contentShape(Rectangle())
            .gesture(DragGesture()
                .onChanged { v in
                    let s0 = dragStart ?? st.offset; if dragStart == nil { dragStart = s0 }
                    st.offset = st.clamped(CGSize(width: s0.width + v.translation.width, height: s0.height + v.translation.height), zoom: st.zoom)
                }
                .onEnded { _ in dragStart = nil })
            .simultaneousGesture(MagnificationGesture()
                .onChanged { m in let z0 = zoomStart ?? st.zoom; if zoomStart == nil { zoomStart = z0 }; st.zoom = min(5, max(1, z0 * m)) }
                .onEnded { _ in zoomStart = nil; st.offset = st.clamped(st.offset, zoom: st.zoom) })
            .onAppear { st.viewSize = size }
            .onChange(of: size) { st.viewSize = $0 }
        }
        .aspectRatio(1, contentMode: .fit)
        .clipShape(RoundedRectangle(cornerRadius: 16))
    }
}

/// Small live camera view, so you can see what the face finder sees.
struct CameraPreview: UIViewRepresentable {
    let session: AVCaptureSession
    func makeUIView(context: Context) -> PreviewUIView { let v = PreviewUIView(); v.layer2.session = session; v.layer2.videoGravity = .resizeAspectFill; return v }
    func updateUIView(_ v: PreviewUIView, context: Context) {}
    final class PreviewUIView: UIView {
        override class var layerClass: AnyClass { AVCaptureVideoPreviewLayer.self }
        var layer2: AVCaptureVideoPreviewLayer { layer as! AVCaptureVideoPreviewLayer }
    }
}
