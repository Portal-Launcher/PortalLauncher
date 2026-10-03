import QtQuick
import Portal
import Portal.Backend

// Light or dark, and an accent, tried on a live copy of the library.
SetupStep {
    id: step

    title: qsTr("Make it yours")
    lead: qsTr("Two choices, both easy to change later. The preview is your real library, so what you see is what you get.")

    readonly property real choicesWidth: 318
    // The preview takes the width that is left, as tall as that makes it, and
    // the choices sit centered beside it.
    readonly property real fit: Math.min((bodyWidth - choicesWidth - 24) / preview.designWidth, bodyMax / preview.designHeight)
    bodyNatural: Math.round(preview.designHeight * fit)

    Column {
        id: left
        y: Math.max(0, Math.round((parent.height - height) / 2))
        width: step.choicesWidth
        spacing: 22

        SetupAppearanceChoices {
            id: choices
            width: step.choicesWidth
        }

        Label {
            width: step.choicesWidth - 24
            text: Setup.colorMode === "system" ? qsTr("Portal follows Windows, which is set to %1 right now.").arg(Setup.systemDark ? qsTr("dark") : qsTr("light"))
                : qsTr("Covers and artwork keep their own colors. The accent marks what you can act on.")
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.35
        }
    }

    SetupLibraryPreview {
        id: preview

        anchors.right: parent.right
        width: Math.round(designWidth * step.fit)
        height: Math.round(designHeight * step.fit)
    }
}
