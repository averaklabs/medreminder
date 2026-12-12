import Testing
@testable import DidI

struct DoseColorsTests {
    @Test func `every palette color has a spoken name`() {
        #expect(DoseColors.names.count == DoseColors.palette.count)
    }

    @Test func `unknown indexes fall back to slate`() {
        #expect(DoseColors.name(nil) == "Slate")
        #expect(DoseColors.name(99) == "Slate")
        #expect(DoseColors.rgb(99) == 0x475569)
    }

    @Test func `picker colors are all in the palette`() {
        #expect(LinkProto.pickerColors.allSatisfy { DoseColors.palette.indices.contains($0) })
    }
}
