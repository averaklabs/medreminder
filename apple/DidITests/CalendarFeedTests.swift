import Foundation
import Testing
@testable import DidI

/// The iCalendar rules the TV uses (DidI/CalendarFeed.swift). Expected dates were worked out with
/// Python's datetime and zoneinfo, independently of this code.
struct CalendarFeedTests {
    private static let windowStart = ISO8601DateFormatter().date(from: "2026-09-30T00:00:00Z")!
    private static let chicago = TimeZone(identifier: "America/Chicago")!

    private func events(_ lines: String, days: Int = 90) -> [CalendarFeed.Event] {
        let ics = "BEGIN:VCALENDAR\nBEGIN:VEVENT\n\(lines)\nEND:VEVENT\nEND:VCALENDAR\n"
        return CalendarFeed.expand(CalendarFeed.parse(ics), from: Self.windowStart, days: days)
    }

    /// "2026-10-12 09:00" in Chicago
    private func local(_ d: Date) -> String {
        PosixFormat.string(d, "yyyy-MM-dd HH:mm", timeZone: Self.chicago)
    }

    private func repeating(_ rule: String, start: String = "20261001T090000", extra: String = "") -> [String] {
        events("SUMMARY:Test\nDTSTART;TZID=America/Chicago:\(start)\nRRULE:\(rule)\(extra)").map { local($0.start) }
    }

    @Test func `every other week on Monday and Wednesday`() {
        // the week holding the start (Mon 28 Sep) is week 0; its Mon/Wed are before the start
        let got = repeating("FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE")
        #expect(got.prefix(4) == ["2026-10-12 09:00", "2026-10-14 09:00", "2026-10-26 09:00", "2026-10-28 09:00"])
        #expect(got.count == 12)   // to 23 Dec; 4 Jan is past the 90 days
    }

    @Test func `second Sunday of the month`() {
        #expect(repeating("FREQ=MONTHLY;BYDAY=2SU") == ["2026-10-11 09:00", "2026-11-08 09:00", "2026-12-13 09:00"])
    }

    @Test func `last Friday of the month`() {
        #expect(repeating("FREQ=MONTHLY;BYDAY=-1FR") == ["2026-10-30 09:00", "2026-11-27 09:00", "2026-12-25 09:00"])
    }

    @Test func `count stops it`() {
        #expect(repeating("FREQ=DAILY;COUNT=3") == ["2026-10-01 09:00", "2026-10-02 09:00", "2026-10-03 09:00"])
    }

    @Test func `until is inclusive`() {
        // 09:00 CDT on 5 Oct is 14:00 UTC
        #expect(repeating("FREQ=DAILY;UNTIL=20261005T140000Z").count == 5)
    }

    @Test func `an excluded date still counts toward COUNT`() {
        let got = repeating("FREQ=WEEKLY;COUNT=4", extra: "\nEXDATE;TZID=America/Chicago:20261008T090000")
        #expect(got == ["2026-10-01 09:00", "2026-10-15 09:00", "2026-10-22 09:00"])
    }

    @Test func `local time holds across the end of daylight saving`() {
        let got = events("SUMMARY:Pills\nDTSTART;TZID=America/Chicago:20261031T090000\nRRULE:FREQ=DAILY;COUNT=3")
        #expect(got.map { local($0.start) } == ["2026-10-31 09:00", "2026-11-01 09:00", "2026-11-02 09:00"])
        let utcHours = got.map { PosixFormat.string($0.start, "HH", timeZone: .gmt) }
        #expect(utcHours == ["14", "15", "15"])
    }

    @Test func `yearly on the fourth Thursday of November`() {
        let got = repeating("FREQ=YEARLY;BYMONTH=11;BYDAY=4TH", start: "20261126T120000")
        #expect(got.isEmpty == false)
        let long = events("SUMMARY:T\nDTSTART;TZID=America/Chicago:20261126T120000\nRRULE:FREQ=YEARLY;BYMONTH=11;BYDAY=4TH",
                          days: 450).map { local($0.start) }
        #expect(long == ["2026-11-26 12:00", "2027-11-25 12:00"])
    }

    @Test func `all day with an exclusive end`() throws {
        let e = try #require(events("SUMMARY:Trip\nDTSTART;VALUE=DATE:20261010\nDTEND;VALUE=DATE:20261012").first)
        #expect(e.allDay)
        #expect(e.end.timeIntervalSince(e.start) == 2 * 86400)
    }

    @Test func `folded, escaped title with a person prefix`() throws {
        let ics = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nSUMMARY:Evan: Dentist\\, then\r\n  lunch\r\n"
            + "DTSTART:20261015T150000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n"
        let e = try #require(CalendarFeed.expand(CalendarFeed.parse(ics), from: Self.windowStart, days: 90).first)
        #expect(e.who == "Evan")
        #expect(e.title == "Dentist, then lunch")
    }

    @Test(arguments: [
        ("All: Trash pickup", "All", "Trash pickup"),
        ("Karen:Yoga", "Karen", "Yoga"),
        ("Meet at 10:30", nil, "Meet at 10:30"),       // more than one word before the colon
        ("No prefix", nil, "No prefix"),
    ] as [(String, String?, String)])
    func `person prefix`(title: String, who: String?, rest: String) {
        let (w, t) = CalendarFeed.split(title)
        #expect(w == who)
        #expect(t == rest)
    }
}
