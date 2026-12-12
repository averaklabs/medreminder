import SwiftUI

/// The overdue border: red, pulsing. It starts its own pulse when it appears, so a card that turns
/// overdue while on screen pulses too (a pulse started by the card's onAppear never reached a border
/// added later).
struct PulsingBorder: View {
    var cornerRadius: CGFloat
    var style: RoundedCornerStyle = .continuous
    var lineWidth: CGFloat
    var color: Color = DoseColors.overdue
    @State private var bright = false

    var body: some View {
        RoundedRectangle(cornerRadius: cornerRadius, style: style)
            .strokeBorder(color, lineWidth: lineWidth)
            .opacity(bright ? 1 : 0.35)
            .onAppear {
                withAnimation(.easeInOut(duration: 0.8).repeatForever()) { bright = true }
            }
    }
}
