import SwiftUI

struct CockpitView: View {
    @ObservedObject var model: CockpitViewModel
    var body: some View {
        GeometryReader { g in
            ScrollView {
                VStack(spacing: 14) {
                    HStack {
                        Spacer()
                        RoundButton(icon: "gearshape", label: "Configuración") { model.settings = true }
                    }
                    let artHeight = max(g.size.height, g.size.width * 1376 / 768)
                    Spacer(minLength: max(0, g.size.height / 2 - artHeight * 0.22 - 48))
                    HStack {
                        Image(systemName: "antenna.radiowaves.left.and.right").foregroundStyle(Ink.lavender)
                            .frame(width: 40, height: 40).background(Ink.elevated, in: Circle())
                        VStack(alignment: .leading, spacing: 4) {
                            HStack(spacing: 6) {
                                Circle().fill(statusColor).frame(width: 8, height: 8)
                                Text(linkTitle).font(.subheadline.bold()).foregroundStyle(statusColor)
                            }
                            Text(model.name).font(.caption).foregroundStyle(Ink.subtitle)
                        }
                        Spacer()
                        if model.link == .disconnected {
                            Button("Reconectar") { model.reconnect() }.font(.caption.bold()).padding(10).surface(Ink.elevated, radius: 12)
                        }
                    }.padding(12).surface()
                    UnifiedDialView(model: model)
                    Text(model.starting || model.status.arrancando ? "⚡ Arrancando motor…" : (model.status.contacto ? "Contacto: ON" : "Contacto: OFF"))
                        .font(.subheadline.bold()).monospacedDigit()
                        .foregroundStyle(model.starting ? Ink.warning : (model.status.contacto ? Ink.lavender : Ink.subtitle))
                    Text("Toca para encender/apagar • Mantén presionado para arrancar")
                        .font(.caption).foregroundStyle(Ink.muted).lineLimit(1).minimumScaleFactor(0.75)
                    Group {
                        if model.message.isEmpty { Color.clear.frame(height: 48) }
                        else { Text(model.message).font(.caption).padding(10).frame(maxWidth: .infinity, minHeight: 48).surface(Ink.error, radius: 16, border: Ink.danger) }
                    }
                }.padding(.horizontal).padding(.bottom, 16)
            }.refreshable {
                await MainActor.run {
                    UIImpactFeedbackGenerator(style: .soft).impactOccurred()
                }
                await model.refresh()
            }
        }.artwork("moto_menu", veil: .black.opacity(0.25))
    }
    private var linkTitle: String {
        switch model.link { case .connected: return "Conectado"; case .connecting: return "Conectando…"; case .disconnected: return "Desconectado" }
    }
    private var statusColor: Color {
        switch model.link { case .connected: return Ink.connected; case .connecting: return Ink.warning; case .disconnected: return Ink.danger }
    }
}

private struct UnifiedDialView: View {
    @ObservedObject var model: CockpitViewModel
    @Environment(\.scenePhase) private var phase
    @GestureState private var tracking = false
    @State private var pressed = false
    @State private var held = false
    @State private var cancelled = false
    @State private var began: Date?
    @State private var threshold: Task<Void, Never>?
    private var running: Bool { model.starting || model.status.arrancando }
    private var accent: Color { running ? Ink.warning : (model.status.contacto ? Ink.primary : Ink.line) }

    var body: some View {
        ZStack {
            TimelineView(.animation(minimumInterval: 1 / 30, paused: !running)) { context in
                let pulse = 0.86 + 0.14 * cos(context.date.timeIntervalSinceReferenceDate * .pi * 5)
                Circle().fill(Ink.surface)
                    .overlay { Circle().fill(RadialGradient(colors: [running ? Ink.warning.opacity(0.42) : Ink.glow.opacity(model.status.contacto ? 0.4 : 0), .clear], center: .center, startRadius: 50, endRadius: 130)) }
                    .overlay { Circle().strokeBorder(accent, lineWidth: 2) }.opacity(running ? pulse : 1)
            }
            Circle().fill(RadialGradient(colors: [model.status.contacto ? Ink.deep : Ink.elevated, Ink.elevated], center: .center, startRadius: 5, endRadius: 82))
                .overlay { Circle().strokeBorder(Ink.line, lineWidth: 1.5) }
                .overlay { Logo(size: 108).opacity(model.status.contacto ? 1 : 0.85) }
                .frame(width: 164, height: 164).scaleEffect(model.starting ? 0.91 : (pressed ? 0.95 : 1))
                .animation(.easeOut(duration: pressed ? 0.08 : 0.15), value: pressed)
                .contentShape(Circle()).gesture(gesture)
                .accessibilityElement(children: .ignore).accessibilityLabel("Control de la moto").accessibilityAddTraits(.isButton)
                .accessibilityAction { toggle() }
                .accessibilityAction(named: "Arrancar durante 1,3 segundos") { Task { do { try await model.timedStart() } catch { model.message = error.localizedDescription } } }
        }.frame(width: 260, height: 260)
        .onChange(of: tracking) { _, value in if !value { cancel() } }
        .onChange(of: phase) { _, value in if value != .active { cancel() } }
        .onChange(of: model.link) { _, value in if value != .connected { cancel() } }
        .onChange(of: model.settings) { _, shown in if shown { cancel() } }
        .onDisappear { cancel() }
    }
    private var gesture: some Gesture {
        DragGesture(minimumDistance: 0).updating($tracking) { _, state, _ in state = true }
            .onChanged { value in
                guard model.link == .connected, phase == .active, !cancelled else { return }
                if hypot(value.translation.width, value.translation.height) > 14 {
                    cancel(); cancelled = true; return
                }
                guard !pressed else { return }
                pressed = true; held = false; began = value.time
                threshold = Task { @MainActor in
                    do { try await Task.sleep(for: .milliseconds(375)) } catch { return }
                    guard pressed, !cancelled else { return }
                    held = true
                    model.beginStart()
                }
            }
            .onEnded { value in
                let tap = pressed && !cancelled && !held && value.time.timeIntervalSince(began ?? .distantPast) < 0.375
                cancel()
                if tap { toggle() }
            }
    }
    private func cancel() {
        threshold?.cancel()
        if held { model.finishStart() }
        held = false; pressed = false; cancelled = false; began = nil
    }
    private func toggle() {
        Task { do { try await model.contact() } catch { model.message = error.localizedDescription } }
    }
}
