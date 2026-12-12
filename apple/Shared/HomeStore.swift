import HomeKit
import Observation
import OSLog

/// One dose tile from the Pill Reminder bridge (an On/Off plug per dose, firmware 7e).
struct DoseTile: Identifiable {
    let id: UUID          // HMAccessory.uniqueIdentifier
    let label: String     // accessory name: NodeLabel "Karen 0930", unless renamed in Home
    let name: String      // label without the time / weekday: "Karen"
    let minute: Int?      // minute of the day the dose is due
    let weekday: Int?     // Calendar weekday (1 = Sunday) for weekly doses, nil = daily
    let colorIndex: Int?  // dose palette index, from the SerialNumber
    let room: String
    var taken: Bool?      // nil until HomeKit has a value
}

/// The Pill Reminder itself (the Matter bridge) as Home knows it
struct ReminderInfo {
    let name: String      // its name in Home
    let model: String
    let firmware: String
}

/// Reads the Pill Reminder's accessories from Apple Home and follows their changes.
@Observable
final class HomeStore: NSObject {
    enum Status: Equatable {
        case loading
        case noAccess          // the user said no, or HomeKit is restricted
        case noHome
        case noReminder        // homes exist, but no Averak Labs accessories in them
        case ready
    }

    private(set) var status: Status = .loading
    private(set) var homeName = ""
    private(set) var doses: [DoseTile] = []
    private(set) var overdue: Bool? = nil   // the "Dose overdue" contact sensor: open = overdue
    private(set) var reminder: ReminderInfo? = nil

    @ObservationIgnored private let manager = HMHomeManager()
    @ObservationIgnored private var followed: Set<UUID> = []   // characteristics already set up
    @ObservationIgnored private var power: [UUID: HMCharacteristic] = [:]  // dose id -> On/Off

    static let manufacturer = "Averak Labs"
    /// HAP Serial Number characteristic. HMCharacteristicTypeSerialNumber is deprecated (no
    /// HMAccessory property replaced it) but the characteristic is still there and readable.
    private static let serialNumberType = "00000030-0000-1000-8000-0026BB765291"

    override init() {
        super.init()
        manager.delegate = self
    }

    /// Take (true) or undo (false) a dose, like its switch in Home. The C5 refuses doses not due
    /// today and sets the switch back; the change comes back through the notifications.
    func setTaken(_ dose: DoseTile, _ taken: Bool) async throws {
        #if targetEnvironment(simulator)
        if let i = doses.firstIndex(where: { $0.id == dose.id }), power[dose.id] == nil {
            doses[i].taken = taken
            return
        }
        #endif
        guard let c = power[dose.id] else {
            Log.home.error("no On/Off characteristic for a dose; change not sent")
            return
        }
        do {
            try await c.writeValue(taken)
        } catch {
            Log.home.error("write \(taken, privacy: .public) failed: \(error.localizedDescription, privacy: .public)")
            throw error
        }
    }

    private func reload() {
        if manager.authorizationStatus.contains(.determined),
           !manager.authorizationStatus.contains(.authorized) {
            status = .noAccess
            Log.home.notice("no HomeKit access")
            #if targetEnvironment(simulator)
            showSample()
            #endif
            return
        }
        guard let home = manager.homes.first(where: { $0.isPrimary }) ?? manager.homes.first else {
            status = .noHome
            #if targetEnvironment(simulator)
            showSample()
            #endif
            return
        }
        homeName = home.name

        let ours = home.accessories.filter { $0.manufacturer == Self.manufacturer }
        guard !ours.isEmpty else {
            status = .noReminder
            doses = []
            overdue = nil
            return
        }

        if let bridge = ours.first(where: { !$0.isBridged }) {
            reminder = ReminderInfo(name: bridge.name, model: bridge.model ?? "",
                                    firmware: bridge.firmwareVersion ?? "")
        }

        var tiles: [DoseTile] = []
        var sensor: Bool? = nil
        power = [:]
        for accessory in ours {
            accessory.delegate = self
            let serial = accessory.services
                .first { $0.serviceType == HMServiceTypeAccessoryInformation }?
                .characteristics.first { $0.characteristicType == Self.serialNumberType }
            if let serial { follow(serial, notify: false) }
            for service in accessory.services {
                switch service.serviceType {
                case HMServiceTypeOutlet, HMServiceTypeSwitch, HMServiceTypeLightbulb:
                    guard let on = service.characteristics.first(where: {
                        $0.characteristicType == HMCharacteristicTypePowerState
                    }) else { continue }
                    follow(on, notify: true)
                    power[accessory.uniqueIdentifier] = on
                    tiles.append(Self.tile(accessory, serial: serial?.value as? String,
                                           taken: on.value as? Bool))
                case HMServiceTypeContactSensor:
                    guard let contact = service.characteristics.first(where: {
                        $0.characteristicType == HMCharacteristicTypeContactState
                    }) else { continue }
                    follow(contact, notify: true)
                    // HomeKit ContactSensorState: 0 = contact detected (closed), 1 = open.
                    if let v = contact.value as? Int { sensor = (v == 1) }
                default:
                    continue
                }
            }
        }
        doses = tiles.sorted { ($0.minute ?? 9999, $0.label) < ($1.minute ?? 9999, $1.label) }
        overdue = sensor
        status = .ready
    }

    /// Once per characteristic: read the current value (the cached one can be stale) and, for
    /// values that change, ask for notifications. Both answers come back through reload().
    private func follow(_ c: HMCharacteristic, notify: Bool) {
        guard followed.insert(c.uniqueIdentifier).inserted else { return }
        if notify && !c.isNotificationEnabled {
            c.enableNotification(true) { error in
                if let error {
                    Log.home.error("notifications not enabled: \(error.localizedDescription, privacy: .public)")
                }
            }
        }
        c.readValue { error in
            if let error {
                // the cached value stays; the next notification or homes update tries again
                Log.home.error("read failed: \(error.localizedDescription, privacy: .public)")
            }
            Task { @MainActor in self.reload() }
        }
    }

    // MARK: Parsing

    private static let weekdays = ["SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"]

    /// What a dose tile's serial and name say
    struct DoseFields: Equatable {
        var name: String
        var minute: Int? = nil     // minute of the day
        var weekday: Int? = nil    // Calendar weekday, 1 = Sunday; nil = daily
        var color: Int? = nil      // palette index
    }

    /// Time, weekday and color come from the SerialNumber the C5 sets ("K-0930-TUE-C03"), which
    /// a rename in Home doesn't touch; the label ("Karen 0930 TUE") is the fallback for the time and
    /// weekday. The name is the label without its trailing time / weekday words.
    static func doseFields(serial: String?, label: String) -> DoseFields {
        var f = DoseFields(name: label)
        if let serial {
            for part in serial.split(separator: "-") {
                if let m = minuteOfDay(part) { f.minute = m }
                if let w = weekdays.firstIndex(of: String(part)) { f.weekday = w + 1 }
                if part.hasPrefix("C"), let c = Int(part.dropFirst()) { f.color = c }
            }
        }
        var words = label.split(separator: " ")
        while let last = words.last, minuteOfDay(last) != nil || weekdays.contains(String(last)) {
            if f.minute == nil, let m = minuteOfDay(last) { f.minute = m }
            if f.weekday == nil, let w = weekdays.firstIndex(of: String(last)) { f.weekday = w + 1 }
            words.removeLast()
        }
        if !words.isEmpty { f.name = words.joined(separator: " ") }
        return f
    }

    private static func tile(_ a: HMAccessory, serial: String?, taken: Bool?) -> DoseTile {
        let f = doseFields(serial: serial, label: a.name)
        return DoseTile(id: a.uniqueIdentifier,
                        label: a.name,
                        name: f.name,
                        minute: f.minute,
                        weekday: f.weekday,
                        colorIndex: f.color,
                        room: a.room?.name ?? "",
                        taken: taken)
    }

    /// "0930" -> 570
    private static func minuteOfDay(_ s: Substring) -> Int? {
        guard s.count == 4, s.allSatisfy(\.isASCII), let v = Int(s) else { return nil }
        let h = v / 100, m = v % 100
        return h < 24 && m < 60 ? h * 60 + m : nil
    }
}

extension HomeStore: HMHomeManagerDelegate {
    nonisolated func homeManagerDidUpdateHomes(_ manager: HMHomeManager) {
        Task { @MainActor in self.reload() }
    }

    nonisolated func homeManager(_ manager: HMHomeManager,
                                 didUpdate status: HMHomeManagerAuthorizationStatus) {
        Task { @MainActor in self.reload() }
    }
}

extension HomeStore: HMAccessoryDelegate {
    nonisolated func accessory(_ accessory: HMAccessory, service: HMService,
                               didUpdateValueFor characteristic: HMCharacteristic) {
        Task { @MainActor in self.reload() }
    }

    nonisolated func accessoryDidUpdateName(_ accessory: HMAccessory) {
        Task { @MainActor in self.reload() }
    }
}

#if targetEnvironment(simulator)
extension HomeStore {
    /// Simulators have no Apple Home: sample doses around the current time (one taken, the next due in
    /// 20 min, later ones) so the layouts can be seen. Taps change them locally. Never in device builds.
    fileprivate func showSample() {
        guard doses.isEmpty else { status = .ready; return }
        let now = Calendar.current.dateComponents([.hour, .minute], from: .now)
        // kept inside the day (late at night the next one is further off rather than after midnight)
        let m = min(max((now.hour ?? 12) * 60 + (now.minute ?? 0), 150), 1440 - 385)
        func at(_ offset: Int) -> Int { (m + offset) / 5 * 5 }
        let sample: [(String, Int, Int, Bool)] = [
            ("Alex", at(-150), 0, true), ("Sam", at(20), 4, false), ("Vitamin D", at(140), 9, false),
            ("Alex", at(260), 13, false), ("Sam", at(380), 8, false),
        ]
        homeName = "Sample Home"
        let nowMinute = (now.hour ?? 12) * 60 + (now.minute ?? 0)
        // SIMCTL_CHILD_DIDI_SAMPLE_LATE=1: one dose 20 min late, the overdue sensor open (the TV's alert)
        let late = ProcessInfo.processInfo.environment["DIDI_SAMPLE_LATE"] != nil
        var all: [(String, Int, Int, Bool)] = sample
        if late { all.append(("Jordan", max(0, nowMinute - 20) / 5 * 5, 24, false)) }
        doses = all.map { (name: String, minute: Int, color: Int, taken: Bool) -> DoseTile in
            let done = taken || (minute < nowMinute && name != "Jordan")
            // past ones taken, so nothing is due unless tapped (keeps the ambient screen testable)
            return DoseTile(id: UUID(), label: "\(name) \(Today.time(minute))", name: name, minute: minute, weekday: nil,
                     colorIndex: color, room: "Kitchen", taken: done)
        }.sorted { ($0.minute ?? 0) < ($1.minute ?? 0) }
        overdue = late
        status = .ready
    }
}
#endif
