import OSLog

/// os Logger per area. Dose names, calendar titles and the feed URL are private: interpolate them only
/// with the default (redacted) privacy. Codes, counts and status values may be `.public`.
/// Read on the Mac: `log stream --predicate 'subsystem == "com.averaklabs.meddot"'` (or Console).
nonisolated enum Log {   // Loggers are Sendable: usable from HomeKit's callback queues
    private static let subsystem = "com.averaklabs.meddot"
    static let home = Logger(subsystem: subsystem, category: "home")
    static let link = Logger(subsystem: subsystem, category: "link")
    static let calendar = Logger(subsystem: subsystem, category: "calendar")
    static let weather = Logger(subsystem: subsystem, category: "weather")
}
