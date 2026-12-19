import SwiftUI

/// 04 Satin's starting values (MORPHA.tokens.json 0.1). One place to change them.
enum Theme {
    static let canvas = Color(hex: 0x08090B)
    static let panel = Color(hex: 0x202125)
    static let line = Color(hex: 0x383A40)
    static let ink = Color(hex: 0xF4F3EE)
    static let secondary = Color(hex: 0xAFB2B9)
    static let action = Color(hex: 0xC8FF55)   // transport, navigation, primary actions
    static let focus = Color(hex: 0xFF699F)    // the current musical edit
    static let mod = Color(hex: 0x61E2D4)      // modulation

    static let inset: CGFloat = 16
    static let touch: CGFloat = 44

    static func titleFont() -> Font { .system(size: 19, weight: .semibold) }
    static func valueFont() -> Font { .system(size: 16, weight: .medium) }
    static func labelFont() -> Font { .system(size: 12, weight: .regular, design: .monospaced) }
    static func actionFont() -> Font { .system(size: 13, weight: .semibold, design: .monospaced) }

    static let press = 0.09
    static let selection = 0.17
}

extension Color {
    init(hex: UInt32) {
        self.init(.sRGB,
                  red: Double((hex >> 16) & 0xFF) / 255,
                  green: Double((hex >> 8) & 0xFF) / 255,
                  blue: Double(hex & 0xFF) / 255,
                  opacity: 1)
    }
}

/// The draft mark: four upright strokes, slanted (Mark.svg).
struct MarkShape: Shape {
    func path(in rect: CGRect) -> Path {
        // Mark.svg's strokes in its 160 x 120 box, skewed -13° as drawn
        let strokes: [(x: CGFloat, y: CGFloat, h: CGFloat)] = [(21, 29, 65), (52, 43, 35), (83, 16, 88), (114, 34, 50)]
        let sx = rect.width / 160, sy = rect.height / 120
        let skew = tan(-13 * CGFloat.pi / 180)
        var p = Path()
        for s in strokes {
            let r = CGRect(x: 14 + s.x, y: s.y, width: 18, height: s.h)
            let slant = CGAffineTransform(a: 1, b: 0, c: skew, d: 1, tx: 0, ty: 0)
            let body = Path(roundedRect: r, cornerRadius: 9).applying(slant)
            p.addPath(body.applying(CGAffineTransform(scaleX: sx, y: sy)).offsetBy(dx: rect.minX, dy: rect.minY))
        }
        return p
    }
}
