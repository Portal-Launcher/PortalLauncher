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
    // The same ink a step and two steps back (facts under a name, a count), and the
    // edges drawn on a picture: a control's outline, and the rim round the picture itself.
    readonly property color onArtMuted: Qt.rgba(1, 1, 1, 0.8)
    readonly property color onArtDim: Qt.rgba(1, 1, 1, 0.45)
    readonly property color onArtLine: Qt.rgba(1, 1, 1, 0.18)
    readonly property color onArtLineStrong: Qt.rgba(1, 1, 1, 0.4)
    readonly property color onArtRim: Qt.rgba(1, 1, 1, 0.08)
    // Light washes for a button that sits on a dark picture: rest, hover, held.
    readonly property color onArtWash: Qt.rgba(1, 1, 1, 0.12)
    readonly property color onArtWashHover: Qt.rgba(1, 1, 1, 0.2)
    readonly property color onArtWashDown: Qt.rgba(1, 1, 1, 0.26)
    // Dark plates a control sits on over a picture: rest, hover, held. A tag (a status
    // pill, the last-played stamp, a Play that is busy) sits on the darkest, so it reads
    // over any picture.
    readonly property color artPlate: Qt.rgba(0.03, 0.02, 0.06, 0.5)
    readonly property color artPlateHover: Qt.rgba(0.03, 0.02, 0.06, 0.66)
    readonly property color artPlateDown: Qt.rgba(0.03, 0.02, 0.06, 0.76)
    readonly property color artTag: Qt.rgba(0.03, 0.02, 0.06, 0.8)
    // Said on such a plate, which is dark in both themes.
    readonly property color onArtPositive: "#2fe07a"
    readonly property color onArtWarning: "#ffb84d"
    // Behind a picture shown on its own (the screenshot viewer).
    readonly property color viewer: Qt.rgba(0.01, 0.008, 0.02, 0.94)
    // Words on a red button (dangerButton).
    readonly property color dangerInk: "#ffffff"
    readonly property color scrim: dark ? Qt.rgba(0.02, 0.015, 0.04, 0.72) : Qt.rgba(0.12, 0.08, 0.2, 0.36)
    // Shadows under what floats, by how far above the page it is: a card or a bar, a
    // menu or a popover, a dialog or the palette.
    readonly property color shadowLow: Qt.rgba(0, 0, 0, dark ? 0.5 : 0.18)
    readonly property color shadow: Qt.rgba(0, 0, 0, dark ? 0.55 : 0.22)
    readonly property color shadowHigh: Qt.rgba(0, 0, 0, dark ? 0.6 : 0.25)
    // The window's own close button, red the way Windows draws it.
    readonly property color closeHover: "#e5283a"
    readonly property color closeDown: "#b3202e"

    readonly property color line: dark ? Qt.rgba(0.78, 0.68, 1, 0.09) : Qt.rgba(0.16, 0.08, 0.3, 0.1)
    readonly property color lineStrong: dark ? Qt.rgba(0.78, 0.68, 1, 0.2) : Qt.rgba(0.16, 0.08, 0.3, 0.22)

    readonly property color text: dark ? "#f4f0fb" : "#17111f"
    readonly property color textMuted: dark ? "#b1a6ca" : "#55486d"
    readonly property color textDim: dark ? "#8b7fa5" : "#6f6286"
    readonly property color textDisabled: dark ? "#544b68" : "#b4abc6"

    // The accent is the vortex violet from the logo. Text on top of it is dark,
    // which is what keeps a bright violet button from looking like a web default.
    readonly property color accentHover: Qt.lighter(accent, 1.1)
    readonly property color accentPressed: Qt.darker(accent, 1.14)
    readonly property color accentInk: "#150a24"
    // A button in the accent has white words on it, and the accent is taken down as far as they
    // need (deepened). One that would no longer be itself by then (gold, turquoise) is left as it
    // is, with the dark words.
    readonly property color button: deepened(accent)
    readonly property bool buttonTakesWhite: takesWhite(button)
    readonly property color buttonHover: buttonTakesWhite ? Qt.darker(button, 1.09) : accentHover
    readonly property color buttonPressed: buttonTakesWhite ? Qt.darker(button, 1.22) : accentPressed
    readonly property color buttonInk: buttonTakesWhite ? "#ffffff" : accentInk
    // The same for the red ones: Delete, and Stop.
    readonly property color dangerButton: dark ? "#d63657" : "#c9234a"
    readonly property color accentText: dark ? Qt.lighter(accent, 1.12) : Qt.darker(accent, 1.5)
    readonly property color accentWash: Qt.rgba(accent.r, accent.g, accent.b, dark ? 0.14 : 0.12)
    readonly property color accentLine: Qt.rgba(accent.r, accent.g, accent.b, 0.45)

    readonly property color magenta: "#ff4fd8"
    readonly property color positive: dark ? "#2fe07a" : "#0f9a4b"
    readonly property color warning: dark ? "#ffb84d" : "#945700"
    readonly property color danger: dark ? "#ff5d7c" : "#c9234a"
    readonly property color info: dark ? "#6cb8ff" : "#1d6fc4"

    // Loader colors, used for the small tags on instances.
    function loaderColor(loader) {
        switch (String(loader).toLowerCase()) {
        case "fabric": return dark ? "#dbc8a0" : "#7b6029"
        case "forge": return dark ? "#8fa7d9" : "#34508f"
        case "neoforge": return dark ? "#f0a35e" : "#a05515"
        case "quilt": return dark ? "#c39bff" : "#6b3fc0"
        default: return dark ? "#8fd98b" : "#28762f"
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
        dark: { sunken: "#07060b", window: "#0b0911", surface: "#13101b", raised: "#1b1726", hover: "#241e33", text: "#f4f0fb", textDim: "#8b7fa5" },
        light: { sunken: "#eae5f2", window: "#f3f0f8", surface: "#ffffff", raised: "#f8f6fc", hover: "#ddd4ec", text: "#17111f", textDim: "#6f6286" }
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

    // Motion. Every kind of thing moves one way, everywhere, with these numbers:
    //
    //   Hover      a step of tone (fill, border, ink) over `fast`. Nothing grows, lifts
    //              or glows. A card with a picture lets the picture lean in to artZoom
    //              over `slow`.
    //   Press      held down, a control shrinks to pressScale over `instant`: cards and
    //              tiles to pressScaleLarge, things the size of an icon to pressScaleSmall.
    //              It acts on release and never waits for an animation to end. A key held
    //              down presses once.
    //   Focus      the FocusRing, at once. It is never animated, so the keyboard is never
    //              behind the hand.
    //   Selection  a marker slides from the old item to the new one (the sidebar, tabs,
    //              segments, a switch's knob) over `normal`, emphasized.
    //   Arriving   a page fades up from enterFrom and rises `rise` px over `normal`,
    //              emphasized. A tab's content and a list that fills in only fade, over
    //              `fast`. What is already on screen stays put.
    //   Floating   menus, popovers, drop-downs, dialogs and the palette fade in over
    //              `fast` and grow from popFrom out of the corner they hang from, `normal`,
    //              emphasized (PopupEnter). Small ones leave with an `instant` fade
    //              (PopupExit), dialogs and the palette with a `fast` one (DialogExit).
    //   Messages   a toast drops `rise` px into its lane over `normal`; it leaves with a fade.
    //   Size       something that opens, folds or changes width (the sidebar, the instance
    //              banner, a Play that grows to show a launch) eases over `slow`,
    //              emphasized, and only the thing itself moves.
    //   Progress   follows the real value over `normal` on the standard curve, the one
    //              thing that eases both ways. Work that has no measure yet runs a short
    //              piece across over `sweep`.
    //   Landing    a row somebody was sent to keeps a wash for markHold, then lets it go
    //              over markFade.
    //   Following  art that leans with the pointer catches up over `follow`.
    //   Scrolling  a wheel notch glides over `wheel`; a jump the app makes (to a section,
    //              a shelf's next page) over `glide`, emphasized.
    //
    // Nothing bounces or overshoots, nothing waits before it answers, and nothing keeps
    // moving at rest. reduceMotion makes every duration 0, so each of these becomes a cut;
    // the loops (`sweep`, `turn`, `pulse`) stand still or step instead.
    readonly property int instant: reduceMotion ? 0 : 70
    readonly property int fast: reduceMotion ? 0 : 120
    readonly property int normal: reduceMotion ? 0 : 180
    readonly property int slow: reduceMotion ? 0 : 280
    readonly property int page: reduceMotion ? 0 : 240
    readonly property int follow: reduceMotion ? 0 : 520
    readonly property int wheel: reduceMotion ? 0 : 240
    readonly property int glide: reduceMotion ? 0 : 420
    readonly property int markHold: 500
    readonly property int markFade: reduceMotion ? 0 : 700
    readonly property int sweep: 1100
    readonly property int turn: 800
    readonly property int pulse: 1800
    readonly property real pressScale: 0.97
    readonly property real pressScaleSmall: 0.92
    readonly property real pressScaleLarge: 0.985
    readonly property real popFrom: 0.96
    readonly property real enterFrom: 0.3
    readonly property int rise: 6
    readonly property real artZoom: 1.04
    readonly property var emphasized: [0.2, 0.0, 0.0, 1.0, 1.0, 1.0]
    readonly property var standard: [0.3, 0.0, 0.3, 1.0, 1.0, 1.0]
    readonly property var exit: [0.4, 0.0, 1.0, 1.0, 1.0, 1.0]

    function takesWhite(c) {
        return 1.05 / (luminance(c) + 0.05) >= 4.5
    }
    // The colour of a button for this accent.
    function deepened(c) {
        const hue = Math.max(0, c.hslHue), full = Math.min(c.hslSaturation, 0.8)
        for (let l = Math.min(c.hslLightness, 0.595); l > c.hslLightness - 0.2; l -= 0.01) {
            const deep = Qt.hsla(hue, full, l, 1)
            if (takesWhite(deep))
                return deep
        }
        return c
    }

    // How bright a colour is, 0 to 1, as contrast is reckoned.
    function luminance(c) {
        const f = v => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
        return 0.2126 * f(c.r) + 0.7152 * f(c.g) + 0.0722 * f(c.b)
    }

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
