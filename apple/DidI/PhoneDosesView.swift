#if os(iOS)
import SwiftUI

/// iPhone / iPad: the next dose as a big card in its color (tap to take, 10 s undo), then
/// today's doses as colored rows (hold a taken one to undo). Same states as the C5.
struct PhoneDosesView: View {
    @Environment(HomeStore.self) private var store
    @State private var undo: (dose: DoseTile, until: Date)? = nil
    @State private var busy = false
    @State private var error: String? = nil
    /// Counts successful takes: the success haptic follows it (not `busy`, which also ends on a failure)
    @State private var takes = 0
    @Environment(\.dynamicTypeSize) private var typeSize

    var body: some View {
        NavigationStack {
            Group {
                switch store.status {
                case .loading:
                    ContentUnavailableView("Reading Apple Home…", systemImage: "house")
                case .noAccess:
                    ContentUnavailableView("Did I? needs access to your home",
                                           systemImage: "lock",
                                           description: Text("Turn it on in Settings > Privacy & Security > HomeKit."))
                case .noHome:
                    ContentUnavailableView("No home found", systemImage: "house")
                case .noReminder:
                    ContentUnavailableView("No Pill Reminder in \(store.homeName)", systemImage: "pills")
                case .ready:
                    TimelineView(.periodic(from: .now, by: 15)) { context in
                        ready(Today(tiles: store.doses, overdueOpen: store.overdue == true, now: context.date),
                              now: context.date)
                    }
                }
            }
            .navigationTitle("Did I?")   // back buttons; the page shows its own title under the badge
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .principal) { Color.clear.frame(width: 1, height: 1) }
                ToolbarItem(placement: .topBarTrailing) {
                    NavigationLink {
                        SettingsView()
                    } label: {
                        Label("Settings", systemImage: "gearshape")
                    }
                }
            }
            .alert("Home didn't take the change", isPresented: Binding(
                get: { error != nil }, set: { if !$0 { error = nil } })) {
                Button("OK", role: .cancel) {}
            } message: {
                Text(error ?? "")
            }
            .sensoryFeedback(.success, trigger: takes)
            // The Undo strip goes away exactly when its 10 s are up (the TimelineView only ticks every 15 s)
            .task(id: undo?.until) {
                guard let until = undo?.until else { return }
                try? await Task.sleep(for: .seconds(max(0, until.timeIntervalSinceNow)))
                if !Task.isCancelled, undo?.until == until { undo = nil }
            }
        }
    }

    private func ready(_ today: Today, now: Date) -> some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 20) {
                // Header: the Averak Labs badge (the app icon, 90 pt; opens About) to the left of the title
                // and the date. At accessibility text sizes the badge goes above, and the date and the time
                // get a line each (side by side they wrapped mid-banner, "· 2207 hrs" alone on a line).
                let stacked = typeSize.isAccessibilitySize
                let header = stacked
                    ? AnyLayout(VStackLayout(alignment: .leading, spacing: 12))
                    : AnyLayout(HStackLayout(spacing: 14))
                header {
                    NavigationLink {
                        AboutView()
                    } label: {
                        Image("AverakBadge")
                            .resizable()
                            .frame(width: 90, height: 90)
                            .clipShape(RoundedRectangle(cornerRadius: 20, style: .continuous))
                    }
                    .buttonStyle(.plain)
                    .accessibilityLabel("About")
                    VStack(alignment: .leading, spacing: 4) {
                        Text("Did I?")
                            .font(.largeTitle.bold())
                        Group {
                            if stacked {
                                Text(PosixFormat.string(now, "EEE d MMM").uppercased())
                                Text(PosixFormat.string(now, "HHmm") + " hrs")
                            } else {
                                Text(Self.banner(now))
                            }
                        }
                        .font(.headline)
                        .foregroundStyle(.secondary)
                    }
                }

                if let next = today.next {
                    NextCard(dose: next, busy: busy) { set(next.tile, taken: true) }
                } else {
                    DoneCard(tomorrow: store.doses.first?.minute)
                }

                if let undo {
                    UndoStrip(dose: undo.dose, until: undo.until) { set(undo.dose, taken: false) }
                }

                if !today.doses.isEmpty {
                    Text("Today")
                        .font(.title3.weight(.semibold))
                        .padding(.top, 4)
                    VStack(spacing: 8) {
                        ForEach(today.doses) { dose in
                            DoseRow(dose: dose, isNext: dose.id == today.next?.id)
                                .contextMenu {
                                    if dose.state == .taken {
                                        Button("Undo \(dose.tile.name) \(Today.time(dose.tile.minute))",
                                               systemImage: "arrow.uturn.backward") {
                                            set(dose.tile, taken: false)
                                        }
                                    } else if dose.state != .upcoming || dose.id == today.next?.id {
                                        Button("Mark taken", systemImage: "checkmark") {
                                            set(dose.tile, taken: true)
                                        }
                                    }
                                }
                        }
                    }
                }
            }
            .padding()
        }
    }

    private func set(_ dose: DoseTile, taken: Bool) {
        busy = true
        Task {
            defer { busy = false }
            do {
                try await store.setTaken(dose, taken)
                undo = taken ? (dose, Date.now.addingTimeInterval(10)) : nil
                if taken { takes += 1 }
            } catch {
                self.error = error.localizedDescription
            }
        }
    }

    /// "WED 25 NOV · 1412 hrs", as on the C5
    private static func banner(_ date: Date) -> String {
        PosixFormat.string(date, "EEE d MMM · HHmm 'hrs'").uppercased().replacingOccurrences(of: "HRS", with: "hrs")
    }
}

// MARK: - Next dose

private struct NextCard: View {
    let dose: Today.Dose
    let busy: Bool
    let take: () -> Void
    // The card's big type grows with the user's text size, like the rest of the page
    @ScaledMetric(relativeTo: .largeTitle) private var timeSize: CGFloat = 56
    @ScaledMetric(relativeTo: .title) private var nameSize: CGFloat = 30
    @Environment(\.dynamicTypeSize) private var typeSize

    private var overdue: Bool { dose.state == .overdue }

    var body: some View {
        let text = DoseColors.text(dose.tile.colorIndex)
        // At accessibility sizes the time fills the width: "in 25 min" goes under it instead of beside it
        let top = typeSize.isAccessibilitySize
            ? AnyLayout(VStackLayout(alignment: .leading, spacing: 8))
            : AnyLayout(HStackLayout(alignment: .firstTextBaseline))
        Button(action: take) {
            VStack(alignment: .leading, spacing: 6) {
                top {
                    Text(Today.time(dose.tile.minute))
                        .font(.system(size: timeSize, weight: .bold, design: .rounded))
                        .monospacedDigit()
                    if !typeSize.isAccessibilitySize { Spacer() }
                    Text(Today.when(dose))
                        .font(.headline)
                        .padding(.horizontal, 10)
                        .padding(.vertical, 4)
                        .foregroundStyle(overdue ? DoseColors.overdue : text)
                        .background(overdue ? AnyShapeStyle(.white) : AnyShapeStyle(text.opacity(0.18)),
                                    in: Capsule())
                }
                Text(dose.tile.name)
                    .font(.system(size: nameSize, weight: .semibold))
                    .lineLimit(3)
                Text(busy ? "Taking…" : "Tap when taken")
                    .font(.subheadline)
                    .opacity(0.85)
                    .padding(.top, 8)
            }
            .foregroundStyle(text)
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(20)
            .background(DoseColors.color(dose.tile.colorIndex), in: RoundedRectangle(cornerRadius: 22))
            .overlay {
                if overdue {
                    PulsingBorder(cornerRadius: 22, style: .circular, lineWidth: 5)
                }
            }
        }
        .buttonStyle(.plain)
        .disabled(busy || dose.state == .upcoming && dose.minutesFromNow > 60)
        .accessibilityLabel("\(dose.tile.name) \(Today.time(dose.tile.minute)), \(Today.when(dose))")
        .accessibilityHint("Marks it taken")
    }
}

private struct DoneCard: View {
    let tomorrow: Int?

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Label("All done today", systemImage: "checkmark.circle.fill")
                .font(.title2.weight(.semibold))
                .foregroundStyle(.green)
            if let tomorrow {
                Text("Next: tomorrow \(Today.time(tomorrow))")
                    .foregroundStyle(.secondary)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(20)
        .background(.fill.tertiary, in: RoundedRectangle(cornerRadius: 22))
    }
}

private struct UndoStrip: View {
    let dose: DoseTile
    let until: Date
    let undo: () -> Void

    var body: some View {
        HStack {
            Text("Took \(dose.name) \(Today.time(dose.minute))")
            Spacer()
            Button("Undo", action: undo)
                .buttonStyle(.borderedProminent)
                .tint(.orange)
        }
        .padding(12)
        .background(.fill.secondary, in: RoundedRectangle(cornerRadius: 14))
    }
}

// MARK: - Today's rows

private struct DoseRow: View {
    let dose: Today.Dose
    let isNext: Bool

    var body: some View {
        DosePill(minute: dose.tile.minute, name: dose.tile.name, color: dose.tile.colorIndex) {
            switch dose.state {
            case .taken: Image(systemName: "checkmark")
            case .overdue: Text("Late").font(.footnote.weight(.bold))
            case .due: Text("Due").font(.footnote.weight(.bold))
            case .upcoming: EmptyView()
            }
        }
        .overlay {
            if dose.state == .overdue {
                RoundedRectangle(cornerRadius: 12).strokeBorder(DoseColors.overdue, lineWidth: 3)
            }
        }
        .opacity(dose.state == .taken ? 0.55 : 1)
    }
}

#Preview {
    PhoneDosesView()
        .environment(HomeStore())
        .environment(AppLink())
}
#endif
