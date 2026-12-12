import Foundation
import Testing
@testable import DidI

/// Today's dose states, as the C5 computes them (Shared/Today.swift)
struct TodayTests {
    private static let chicago: Calendar = {
        var c = Calendar(identifier: .gregorian)
        c.timeZone = TimeZone(identifier: "America/Chicago")!
        return c
    }()

    /// Thursday 2026-11-26 14:00 in Chicago
    private static let now = chicago.date(from: DateComponents(year: 2026, month: 11, day: 26, hour: 14))!

    private static func tile(_ name: String, _ minute: Int?, weekday: Int? = nil, taken: Bool? = false) -> DoseTile {
        DoseTile(id: UUID(), label: name, name: name, minute: minute, weekday: weekday,
                 colorIndex: 0, room: "", taken: taken)
    }

    private func today(_ tiles: [DoseTile], overdueOpen: Bool = false) -> Today {
        Today(tiles: tiles, overdueOpen: overdueOpen, now: Self.now, calendar: Self.chicago)
    }

    @Test func `states follow taken, time and the overdue sensor`() {
        let t = today([Self.tile("A", 9 * 60, taken: true), Self.tile("B", 13 * 60), Self.tile("C", 16 * 60)])
        #expect(t.doses.map(\.state) == [.taken, .due, .upcoming])
        #expect(t.next?.tile.name == "B")
        #expect(t.doses[2].minutesFromNow == 120)

        let late = today([Self.tile("B", 13 * 60 + 18)], overdueOpen: true)
        #expect(late.doses.map(\.state) == [.overdue])
        #expect(Today.when(late.doses[0]) == "Late 42 min")
    }

    @Test func `weekly doses show only on their day`() {
        // 26 Nov 2026 is a Thursday (Calendar weekday 5)
        let t = today([Self.tile("Thu", 600, weekday: 5), Self.tile("Fri", 600, weekday: 6), Self.tile("Daily", 600)])
        #expect(t.doses.map(\.tile.name) == ["Thu", "Daily"])
    }

    @Test func `next is nil when everything is taken`() {
        #expect(today([Self.tile("A", 600, taken: true)]).next == nil)
    }

    @Test(arguments: [
        (25, "in 25 min"), (60, "in 1 h"), (125, "in 2 h 5 min"),
    ])
    func `upcoming wording`(minutes: Int, text: String) {
        let t = today([Self.tile("X", 14 * 60 + minutes)])
        #expect(Today.when(t.doses[0]) == text)
    }

    @Test(arguments: [(570, "0930"), (0, "0000"), (1439, "2359")])
    func `time is 24 h without a colon`(minute: Int, text: String) {
        #expect(Today.time(minute) == text)
    }

    @Test func `unknown time shows dashes`() {
        #expect(Today.time(nil) == "----")
    }
}
