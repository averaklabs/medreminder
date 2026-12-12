import Foundation
import Testing
@testable import DidI

/// The app link's wire helpers (firmware/main/app_link_proto.h)
struct AppLinkTests {
    /// One dose record: uid, minute (LE u16), days, color, name (16 bytes, NUL padded)
    private func record(uid: UInt8, minute: Int, days: UInt8, color: UInt8, name: String) -> [UInt8] {
        var n = Array(name.utf8.prefix(15))
        n += [UInt8](repeating: 0, count: 16 - n.count)
        return [uid, UInt8(minute & 0xff), UInt8(minute >> 8), days, color] + n
    }

    @Test func `doses parse from the C5's list`() throws {
        let bytes = [2] + record(uid: 7, minute: 570, days: 0x7f, color: 8, name: "Karen")
            + record(uid: 9, minute: 1260, days: 1 << 2, color: 0, name: "Vitamin D")
        let doses = try AppLink.parseDoses(bytes)
        #expect(doses == [
            LinkDose(uid: 7, minute: 570, days: 0x7f, color: 8, name: "Karen"),
            LinkDose(uid: 9, minute: 1260, days: 4, color: 0, name: "Vitamin D"),
        ])
        #expect(doses.map(\.repeatText) == ["Daily", "TUE"])
    }

    @Test func `a short list is refused`() {
        let bytes = [2] + record(uid: 7, minute: 570, days: 0x7f, color: 8, name: "Karen")
        #expect(throws: LinkError.self) { try AppLink.parseDoses(bytes) }
        #expect(throws: LinkError.self) { try AppLink.parseDoses([]) }
    }

    @Test func `little-endian u32`() {
        #expect(AppLink.le32bytes(0x1234_5678) == [0x78, 0x56, 0x34, 0x12])
        #expect(AppLink.le32([0, 0x78, 0x56, 0x34, 0x12], 1) == 0x1234_5678)
    }

    /// HMAC-SHA256 truncated to 16 bytes; the expected value is from Python's hmac module
    @Test func `mac matches HMAC-SHA256 truncated to 16 bytes`() {
        let key = (0..<32).map(UInt8.init)
        let mac = AppLink.mac(key, Array("MA\u{1}hello".utf8))
        #expect(mac.map { String(format: "%02x", $0) }.joined() == "860d943522e8feee4eed228de77d9d10")
    }
}
