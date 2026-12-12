import SwiftUI

/// The overdue border: red, pulsing. It starts its own pulse when it appears, so a card that turns
/// overdue while on screen pulses too (a pulse started by the card's onAppear never reached a border
/// added later). With Reduce Motion it stays solid: the red border already says "late".
struct PulsingBorder: View {
    var cornerRadius: CGFloat
    var style: RoundedCornerStyle = .continuous
    var lineWidth: CGFloat
    var color: Color = DoseColors.overdue
    var dim: Double = 0.35          // opacity at the low point
    var period: Double = 0.8        // seconds per half cycle
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @State private var bright = false

    var body: some View {
        RoundedRectangle(cornerRadius: cornerRadius, style: style)
            .strokeBorder(color, lineWidth: lineWidth)
            .opacity(reduceMotion || bright ? 1 : dim)
            .onAppear {
                withAnimation(.easeInOut(duration: period).repeatForever()) { bright = true }
            }
    }
}
