import SwiftUI

enum Ink {
    static let absolute = Color(rgb: 0x050509), main = Color(rgb: 0x0B0A14)
    static let card = Color(rgb: 0x131122), elevated = Color(rgb: 0x1E1B30)
    static let surface = card.opacity(0.8), sheet = card.opacity(0.9)
    static let line = Color(rgb: 0x2D284A), primary = Color(rgb: 0x7C3AED)
    static let deep = Color(rgb: 0x4C1D95), glow = Color(rgb: 0x8B5CF6)
    static let lavender = Color(rgb: 0xA78BFA), neon = Color(rgb: 0xD946EF)
    static let text = Color(rgb: 0xF5F3FF), subtitle = Color(rgb: 0x9CA3AF), muted = Color(rgb: 0x6B6685)
    static let connected = Color(rgb: 0x22C55E), warning = Color(rgb: 0xF59E0B)
    static let danger = Color(rgb: 0xEF4444), error = Color(rgb: 0x1C0B12)
    static let veil = Color(rgb: 0x05050D)
}

extension Color {
    init(rgb: Int) {
        self.init(red: Double(rgb >> 16 & 255)/255, green: Double(rgb >> 8 & 255)/255, blue: Double(rgb & 255)/255)
    }
}

struct PressStyle: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        configuration.label.scaleEffect(configuration.isPressed ? 0.95 : 1)
            .animation(.easeOut(duration: configuration.isPressed ? 0.08 : 0.15), value: configuration.isPressed)
    }
}

/// Imagen por nombre: funciona con el catálogo de Xcode y con archivos sueltos (compilación con xtool).
func artworkImage(_ name: String) -> Image {
    UIImage(named: name).map(Image.init(uiImage:)) ?? Image(name)
}

extension View {
    func surface(_ fill: Color = Ink.surface, radius: CGFloat = 20, border: Color = Ink.line) -> some View {
        background(fill, in: RoundedRectangle(cornerRadius: radius))
            .overlay { RoundedRectangle(cornerRadius: radius).strokeBorder(border, lineWidth: 1).allowsHitTesting(false) }
    }
    func artwork(_ name: String, veil: Color) -> some View {
        background {
            GeometryReader { g in
                artworkImage(name).resizable().scaledToFill().frame(width: g.size.width, height: g.size.height)
                    .clipped().overlay(veil).accessibilityHidden(true)
            }.ignoresSafeArea()
        }
    }
}
struct Logo: View {
    var size: CGFloat
    var body: some View { artworkImage("tharix_logo").resizable().scaledToFit().frame(width: size, height: size).accessibilityLabel("Tharix") }
}
struct RoundButton: View {
    let icon: String
    let label: String
    var size: CGFloat = 48
    let action: () -> Void
    var body: some View {
        Button(action: action) {
            Image(systemName: icon).frame(width: size, height: size)
                .background(Ink.elevated.opacity(0.6), in: Circle())
                .overlay { Circle().strokeBorder(Ink.line) }
        }.accessibilityLabel(label)
    }
}
struct TharixSplashView: View {
    let reconnecting: Bool
    @State private var visible = false
    var body: some View {
        ZStack {
            RadialGradient(colors: [Ink.deep, Ink.absolute], center: .center, startRadius: 0, endRadius: 192).ignoresSafeArea()
            Logo(size: 104).scaleEffect(visible ? 1 : 0.92).opacity(visible ? 1 : 0)
            VStack(spacing: 8) {
                Text(reconnecting ? "Conectando con tu moto…" : "Preparando Bluetooth…").font(.caption).foregroundStyle(Ink.subtitle)
                ProgressView().tint(Ink.glow).controlSize(.small)
            }.offset(y: 92)
        }.onAppear { withAnimation(.easeOut(duration: 0.24)) { visible = true } }
    }
}
