import QtQuick
import Portal

// Text with the type scale built in. Pick a role instead of setting sizes.
Text {
    id: label

    // hero, display, heading, title, body, strong, small, caption, meta
    property string role: "body"
    property bool tabular: false

    readonly property var spec: {
        switch (role) {
        case "hero": return { family: Theme.fontDisplay, size: 56, weight: Font.Normal, caps: true, spacing: 0.4 }
        case "display": return { family: Theme.fontDisplay, size: 32, weight: Font.Normal, caps: true, spacing: 0.3 }
        case "heading": return { family: Theme.fontUi, size: 20, weight: Font.DemiBold, caps: false, spacing: -0.2 }
        case "title": return { family: Theme.fontUi, size: 15, weight: Font.DemiBold, caps: false, spacing: -0.1 }
        case "strong": return { family: Theme.fontUi, size: 13, weight: Font.Medium, caps: false, spacing: 0 }
        case "small": return { family: Theme.fontUi, size: 12, weight: Font.Normal, caps: false, spacing: 0 }
        case "caption": return { family: Theme.fontUi, size: 11, weight: Font.Medium, caps: false, spacing: 0.1 }
        case "meta": return { family: Theme.fontMono, size: 10, weight: Font.Medium, caps: true, spacing: 0.7 }
        default: return { family: Theme.fontUi, size: 13, weight: Font.Normal, caps: false, spacing: 0 }
        }
    }

    color: Theme.text
    font.family: spec.family
    font.pixelSize: spec.size
    font.weight: spec.weight
    font.letterSpacing: spec.spacing
    font.capitalization: spec.caps ? Font.AllUppercase : Font.MixedCase
    font.features: tabular ? ({ "tnum": 1 }) : ({})
    elide: Text.ElideRight
    textFormat: Text.PlainText
    renderType: spec.family === Theme.fontDisplay ? Text.CurveRendering : Text.QtRendering
}
