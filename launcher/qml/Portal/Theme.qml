pragma Singleton

import QtQuick

// Every color, size and timing in the shell comes from here.
// Nothing else in the module hardcodes a color.
QtObject {
    id: theme

    // Inputs. The backend sets these from the user's appearance settings.
    property bool dark: true
    property color accent: "#b46cff"
    property bool reduceMotion: false

    // Surfaces, deepest first. Depth reads from value steps, not borders.
    readonly property color sunken: dark ? "#07060b" : "#eae5f2"
    readonly property color window: dark ? "#0b0911" : "#f3f0f8"
    readonly property color surface: dark ? "#13101b" : "#ffffff"
    readonly property color raised: dark ? "#1b1726" : "#f8f6fc"
    readonly property color hover: dark ? "#241e33" : "#ddd4ec"
    readonly property color pressed: dark ? "#2d2640" : "#cec3e2"
    // The ground of a composed cover. Covers are dark in both looks, like the
    // pictures they stand in for, so this one does not follow the theme.
    readonly property color obsidian: "#0c0a13"
    // What a composed cover is drawn in when the instance's icon has no colour of its own.
    readonly property color inkPale: "#bdb3db"
    // Under a small picture that may be light or dark (an icon to choose from):
    // deep in both looks, so a white icon never sits on a pale tile.
    readonly property color plate: dark ? "#07060b" : "#2b2539"
    readonly property color plateHover: dark ? "#241e33" : "#3b3450"
    // Text and marks on a picture, or on a ground that stays dark in both looks.
    readonly property color onArt: "#ffffff"
    // Text on the danger colour.
    readonly property color dangerInk: "#1a0509"
    readonly property color scrim: dark ? Qt.rgba(0.02, 0.015, 0.04, 0.72) : Qt.rgba(0.12, 0.08, 0.2, 0.36)

    readonly property color line: dark ? Qt.rgba(0.78, 0.68, 1, 0.09) : Qt.rgba(0.16, 0.08, 0.3, 0.1)
    readonly property color lineStrong: dark ? Qt.rgba(0.78, 0.68, 1, 0.2) : Qt.rgba(0.16, 0.08, 0.3, 0.22)

    readonly property color text: dark ? "#f4f0fb" : "#17111f"
    readonly property color textMuted: dark ? "#b1a6ca" : "#55486d"
    readonly property color textDim: dark ? "#7d7197" : "#84779b"
    readonly property color textDisabled: dark ? "#544b68" : "#b4abc6"

    // The accent is the vortex violet from the logo. Text on top of it is dark,
    // which is what keeps a bright violet button from looking like a web default.
    readonly property color accentHover: Qt.lighter(accent, 1.1)
    readonly property color accentPressed: Qt.darker(accent, 1.14)
    readonly property color accentInk: "#150a24"
    readonly property color accentText: dark ? Qt.lighter(accent, 1.12) : Qt.darker(accent, 1.5)
    readonly property color accentWash: Qt.rgba(accent.r, accent.g, accent.b, dark ? 0.14 : 0.12)
    readonly property color accentLine: Qt.rgba(accent.r, accent.g, accent.b, 0.45)

    readonly property color magenta: "#ff4fd8"
    readonly property color positive: dark ? "#2fe07a" : "#0f9a4b"
    readonly property color warning: dark ? "#ffb84d" : "#b26a00"
    readonly property color danger: dark ? "#ff5d7c" : "#c9234a"
    readonly property color info: dark ? "#6cb8ff" : "#1d6fc4"

    // Loader colors, used for the small tags on instances.
    function loaderColor(loader) {
        switch (String(loader).toLowerCase()) {
        case "fabric": return dark ? "#dbc8a0" : "#8a6d2f"
        case "forge": return dark ? "#8fa7d9" : "#34508f"
        case "neoforge": return dark ? "#f0a35e" : "#b4611a"
        case "quilt": return dark ? "#c39bff" : "#6b3fc0"
        default: return dark ? "#8fd98b" : "#2f8a39"
        }
    }

    // Categorical colors for charts, in a fixed order. Slot one stays violet
    // whatever the accent is, so a chart does not repaint when the accent changes.
    // The order was checked for color-blind separation; keep it.
    readonly property var series: dark ? ["#a463f2", "#d9578a", "#3d8fe0", "#c08416", "#1fa08a"]
                                       : ["#8440d8", "#cf4479", "#2a78d6", "#b07a10", "#12907b"]

    // The surface tokens of each look by name, for drawing a miniature of the
    // app in a look that is not the current one (the appearance picker).
    readonly property var looks: ({
        dark: { sunken: "#07060b", window: "#0b0911", surface: "#13101b", raised: "#1b1726", hover: "#241e33", text: "#f4f0fb", textDim: "#7d7197" },
        light: { sunken: "#e7e1f0", window: "#f3f0f8", surface: "#ffffff", raised: "#f8f6fc", hover: "#ece7f5", text: "#17111f", textDim: "#84779b" }
    })

    // Spacing on a 4px grid.
    readonly property int s1: 4
    readonly property int s2: 8
    readonly property int s3: 12
    readonly property int s4: 16
    readonly property int s5: 20
    readonly property int s6: 24
    readonly property int s8: 32
    readonly property int s10: 40
    readonly property int s12: 48
    readonly property int s16: 64

    readonly property int radiusSm: 6
    readonly property int radius: 8
    readonly property int radiusLg: 12
    readonly property int radiusXl: 18

    readonly property int controlHeight: 34
    readonly property int controlHeightSm: 28
    readonly property int controlHeightLg: 42

    // Type
    readonly property string fontUi: interRegular.name
    readonly property string fontDisplay: anton.name
    readonly property string fontMono: monoRegular.name
    readonly property string fontIcons: lucide.name

    readonly property FontLoader interRegular: FontLoader { source: "fonts/Inter-Regular.ttf" }
    readonly property FontLoader interMedium: FontLoader { source: "fonts/Inter-Medium.ttf" }
    readonly property FontLoader interSemiBold: FontLoader { source: "fonts/Inter-SemiBold.ttf" }
    readonly property FontLoader interBold: FontLoader { source: "fonts/Inter-Bold.ttf" }
    readonly property FontLoader anton: FontLoader { source: "fonts/Anton-Regular.ttf" }
    readonly property FontLoader monoRegular: FontLoader { source: "fonts/JetBrainsMono-Regular.ttf" }
    readonly property FontLoader monoMedium: FontLoader { source: "fonts/JetBrainsMono-Medium.ttf" }
    readonly property FontLoader lucide: FontLoader { source: "fonts/lucide.ttf" }

    // Motion. Short and decisive; anything spatial uses the emphasized curve.
    readonly property int instant: reduceMotion ? 0 : 70
    readonly property int fast: reduceMotion ? 0 : 120
    readonly property int normal: reduceMotion ? 0 : 180
    readonly property int slow: reduceMotion ? 0 : 280
    readonly property int page: reduceMotion ? 0 : 240
    readonly property var emphasized: [0.2, 0.0, 0.0, 1.0, 1.0, 1.0]
    readonly property var standard: [0.3, 0.0, 0.3, 1.0, 1.0, 1.0]
    readonly property var exit: [0.4, 0.0, 1.0, 1.0, 1.0, 1.0]

    function alpha(c, a) {
        return Qt.rgba(c.r, c.g, c.b, a)
    }

    function mix(a, b, t) {
        return Qt.rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t)
    }

    // Stable pick from a list for a given string, for default colors and covers.
    function hash(str) {
        let h = 2166136261
        const s = String(str)
        for (let i = 0; i < s.length; i++) {
            h ^= s.charCodeAt(i)
            h = Math.imul(h, 16777619)
        }
        return h >>> 0
    }
}
