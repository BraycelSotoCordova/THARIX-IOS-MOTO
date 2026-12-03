import SwiftUI

private struct PinShake: GeometryEffect {
    var progress: CGFloat
    var animatableData: CGFloat { get { progress } set { progress = newValue } }
    func effectValue(size: CGSize) -> ProjectionTransform {
        let points: [CGFloat] = [0, -6, 5, -3, 2, 0]
        let t = progress.truncatingRemainder(dividingBy: 1) * 5
        let index = min(4, max(0, Int(t)))
        let x = points[index] + (points[index + 1] - points[index]) * (t - CGFloat(index))
        return ProjectionTransform(CGAffineTransform(translationX: x, y: 0))
    }
}

@MainActor
private final class PairingViewModel: ObservableObject {
    @Published var selection: NearbyMoto?
    @Published var pin = ""
    @Published var visible = false
    @Published var remember = true
    @Published var hint = ""

    func submit(to cockpit: CockpitViewModel) -> Bool {
        guard let selection else { hint = "Selecciona un dispositivo Bluetooth."; return false }
        guard pin.count == 6 else { hint = "Ingresa los 6 caracteres del PIN."; return false }
        hint = ""
        Task { [pin, remember] in await cockpit.pair(selection, pin: pin, remember: remember) }
        return true
    }
}

struct PairingView: View {
    @ObservedObject var model: CockpitViewModel
    @ObservedObject var ble: BLEMotoService
    @StateObject private var form = PairingViewModel()
    @State private var shake: CGFloat = 0
    @FocusState private var keyboard: Bool

    var body: some View {
        GeometryReader { g in
            ScrollViewReader { scroll in
                ScrollView {
                    VStack(spacing: 0) {
                        hero.frame(height: max(144, min(g.size.height * 0.44, max(g.size.height * 0.36, g.size.height - 500))))
                        TimelineView(.periodic(from: .now, by: 1)) { context in
                            let seconds = max(0, Int(ceil(model.lockUntil.timeIntervalSince(context.date))))
                            VStack(spacing: 8) {
                                controls.disabled(seconds > 0 || model.busy).opacity(seconds > 0 || model.busy ? 0.45 : 1)
                                if seconds > 0 {
                                    VStack {
                                        Text("PIN bloqueado temporalmente").bold().foregroundStyle(Ink.danger)
                                        Text("Podrás intentarlo de nuevo en").font(.caption)
                                        Text(String(format: "%02d:%02d", seconds / 60, seconds % 60)).monospacedDigit()
                                    }.frame(maxWidth: .infinity).padding().surface(Ink.error, radius: 16, border: Ink.danger)
                                }
                            }.padding(16).frame(maxWidth: 520).frame(maxWidth: .infinity)
                            .background(Ink.sheet, in: UnevenRoundedRectangle(topLeadingRadius: 28, topTrailingRadius: 28))
                            .overlay { UnevenRoundedRectangle(topLeadingRadius: 28, topTrailingRadius: 28).strokeBorder(Ink.line).allowsHitTesting(false) }
                        }
                    }
                }.scrollDismissesKeyboard(.interactively)
                .onChange(of: keyboard) { _, shown in
                    if shown { withAnimation(.easeOut(duration: 0.2)) { scroll.scrollTo("connect", anchor: .bottom) } }
                }
            }
        }.artwork("moto_login", veil: Ink.veil.opacity(0.35))
        .refreshable {
            await MainActor.run {
                UIImpactFeedbackGenerator(style: .soft).impactOccurred()
                ble.scan()
            }
        }
        .onChange(of: model.pinFailures) { _, _ in
            form.pin = ""
            withAnimation(.linear(duration: 0.26)) { shake += 1 }
        }
        .onAppear { ble.scan() }
    }
    private var hero: some View {
        ZStack(alignment: .bottom) {
            LinearGradient(colors: [.clear, Ink.main.opacity(0.85), Ink.absolute.opacity(0.96)], startPoint: .top, endPoint: .bottom)
                .frame(maxHeight: 150)
            VStack(spacing: 8) {
                Logo(size: 52)
                Text("Control inteligente para tu moto").font(.system(size: 13)).foregroundStyle(Ink.subtitle)
            }.padding(.bottom, 20)
        }.frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottom)
        .overlay(alignment: .topTrailing) {
            RoundButton(icon: "gearshape", label: "Configuración", size: 42) { keyboard = false; model.settings = true }.padding(.trailing)
        }
    }

    @ViewBuilder private var controls: some View {
        Menu {
            ForEach(ble.devices) { device in
                Button(device.name) { form.selection = device; form.hint = "" }
            }
            Button("Buscar motos cercanas") { ble.scan() }
        } label: {
            HStack {
                Image(systemName: "antenna.radiowaves.left.and.right").foregroundStyle(Ink.lavender)
                VStack(alignment: .leading, spacing: 2) {
                    Text("Dispositivo Bluetooth").font(.system(size: 11)).foregroundStyle(Ink.lavender)
                    Text(form.selection?.name ?? "— Seleccionar moto —").font(.subheadline)
                }
                Spacer()
                Image(systemName: "chevron.down").font(.caption)
            }.padding(.horizontal).frame(height: 52).surface(Ink.elevated, radius: 14)
        }
        HStack {
            Text("PIN DE SEGURIDAD").font(.caption.bold()).tracking(1).foregroundStyle(Ink.lavender)
            Spacer()
            Button { form.visible.toggle() } label: { Image(systemName: form.visible ? "eye.slash" : "eye").frame(width: 40, height: 40) }
                .accessibilityLabel(form.visible ? "Ocultar PIN" : "Mostrar PIN")
            Button { keyboard.toggle() } label: { Image(systemName: "keyboard").frame(width: 40, height: 40) }
                .accessibilityLabel("Teclado alfanumérico")
        }
        ZStack {
            SecureField("PIN", text: $form.pin).focused($keyboard).opacity(0.01).accessibilityHidden(true)
                .keyboardType(.asciiCapable).textInputAutocapitalization(.never).autocorrectionDisabled()
                .submitLabel(.done).onSubmit(submit)
            HStack(spacing: 8) {
                ForEach(0..<6) { i in
                    let chars = Array(form.pin)
                    Text(i < chars.count ? (form.visible ? String(chars[i]) : "●") : "–")
                        .font(.system(size: 20, weight: .bold)).monospacedDigit()
                        .foregroundStyle(i < chars.count ? Ink.text : Ink.muted)
                        .frame(maxWidth: 44).frame(height: 52)
                        .surface(Ink.elevated, radius: 12, border: i == chars.count ? Ink.glow : Ink.line)
                }
            }.contentShape(Rectangle()).onTapGesture { keyboard = true }
            .accessibilityElement(children: .ignore).accessibilityLabel("PIN de seguridad, \(form.pin.count) de 6 caracteres")
            .accessibilityAddTraits(.isButton).accessibilityAction { keyboard = true }
        }.modifier(PinShake(progress: shake))
        .onChange(of: form.pin) { _, new in
            form.pin = String(new.filter { $0.isASCII && ($0.isLetter || $0.isNumber) }.prefix(6))
            form.hint = ""
        }
        if !keyboard {
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 6), count: 3), spacing: 6) {
                ForEach(["1","2","3","4","5","6","7","8","9","DEL","0","OK"], id: \.self) { key in
                    Button {
                        UIImpactFeedbackGenerator(style: .light).impactOccurred()
                        if key == "OK" { submit() }
                        else if key == "DEL" { if !form.pin.isEmpty { form.pin.removeLast() } }
                        else if form.pin.count < 6 { form.pin += key }
                    } label: {
                        Group {
                            if key == "DEL" { Image(systemName: "delete.left") } else { Text(key) }
                        }.font(.headline).frame(maxWidth: .infinity).frame(height: 48)
                        .background(key == "OK" ? Ink.primary : (key == "DEL" ? Ink.card.opacity(0.6) : Ink.elevated.opacity(0.8)), in: RoundedRectangle(cornerRadius: 12))
                    }.accessibilityLabel(key == "DEL" ? "Borrar" : key)
                }
            }
        }
        Toggle("Recordar dispositivo", isOn: $form.remember).font(.subheadline).frame(minHeight: 44)
        Button(action: submit) {
            Text(model.busy ? "Vinculando…" : "Vincular y Entrar").font(.system(size: 15, weight: .bold)).foregroundStyle(.white)
                .frame(maxWidth: .infinity).frame(height: 54).background(Ink.primary, in: RoundedRectangle(cornerRadius: 16))
        }.id("connect")
        Button("Buscar motos cercanas") { ble.scan() }.font(.caption).foregroundStyle(Ink.lavender).frame(minHeight: 44)
        let feedback = !form.hint.isEmpty ? form.hint : (!ble.availability.isEmpty ? ble.availability : model.message)
        if !feedback.isEmpty { Text(feedback).font(.caption).foregroundStyle(Ink.lavender).multilineTextAlignment(.center) }
    }
    private func submit() {
        if form.submit(to: model) { keyboard = false }
    }
}
