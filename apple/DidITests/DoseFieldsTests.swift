import Testing
@testable import DidI

/// What a dose tile's SerialNumber ("K-0930-TUE-C03") and Home name ("Karen 0930 TUE") say
struct DoseFieldsTests {
    typealias F = HomeStore.DoseFields

    @Test(arguments: [
        ("K-0930-TUE-C03", "Karen 0930 TUE", F(name: "Karen", minute: 570, weekday: 3, color: 3)),
        (nil, "Karen 0930", F(name: "Karen", minute: 570)),
        // renamed in Home: the serial still has the time and color
        ("K-0930-C05", "Morning pills", F(name: "Morning pills", minute: 570, color: 5)),
        (nil, "Vitamin D 2100 SAT", F(name: "Vitamin D", minute: 1260, weekday: 7)),
        // nothing but a time: the name stays the label
        (nil, "0930", F(name: "0930", minute: 570)),
        // not a time of day
        (nil, "Dose 2460", F(name: "Dose 2460")),
        // the serial wins over the label
        ("E-0700-C08", "Evan 0930", F(name: "Evan", minute: 420, color: 8)),
    ] as [(String?, String, F)])
    func `serial and label`(serial: String?, label: String, expected: F) {
        #expect(HomeStore.doseFields(serial: serial, label: label) == expected)
    }
}
