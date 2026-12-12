import Foundation

/// Fixed-format dates ("EEE d MMM", "HHmm", feed timestamps) in en_US_POSIX: one formatter per format
/// and time zone, made once. A DateFormatter is costly to create, and these run on every redraw and for
/// every date in a calendar feed. The time zone is part of the key, so a changed zone gets a new one.
enum PosixFormat {
    private static var cache: [String: DateFormatter] = [:]

    static func formatter(_ format: String, timeZone: TimeZone = .current) -> DateFormatter {
        let key = format + "|" + timeZone.identifier
        if let f = cache[key] { return f }
        let f = DateFormatter()
        f.locale = Locale(identifier: "en_US_POSIX")
        f.dateFormat = format
        f.timeZone = timeZone
        cache[key] = f
        return f
    }

    static func string(_ date: Date, _ format: String, timeZone: TimeZone = .current) -> String {
        formatter(format, timeZone: timeZone).string(from: date)
    }
}
