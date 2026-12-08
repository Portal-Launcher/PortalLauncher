import QtQuick
import Portal
import "LabelRoles.js" as Roles

// Text with the type scale built in. Pick a role instead of setting sizes.
Text {
    id: label

    // hero, display, heading, title, body, strong, small, caption, group, meta
    property string role: "body"
    property bool tabular: false

    // Shared by every label of the role (see LabelRoles.js).
    readonly property var spec: Roles.of(role)

    color: Theme.text
    font.family: spec.face === 1 ? Theme.fontDisplay : spec.face === 2 ? Theme.fontMono : Theme.fontUi
    font.pixelSize: spec.size
    font.weight: spec.weight
    font.letterSpacing: spec.spacing
    font.capitalization: spec.caps ? Font.AllUppercase : Font.MixedCase
    font.features: tabular ? Roles.tabular : Roles.plain
    elide: Text.ElideRight
    textFormat: Text.PlainText
    renderType: spec.face === 1 ? Text.CurveRendering : Text.QtRendering
}
