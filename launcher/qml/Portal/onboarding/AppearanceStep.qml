import QtQuick
import Portal
import Portal.Backend

// Light or dark, and an accent, tried on a live copy of the library.
SetupStep {
    id: step

    title: qsTr("Make it yours")
    lead: qsTr("Two choices, both easy to change later. The preview is your real library, so what you see is what you get.")

    readonly property real choicesWidth: 318

    SetupAppearanceChoices {
        id: choices
        width: step.choicesWidth
        y: 4
    }

    Label {
        anchors.top: choices.bottom
        anchors.topMargin: 22
        width: step.choicesWidth - 24
        text: Setup.colorMode === "system" ? qsTr("Portal follows Windows, which is set to %1 right now.").arg(Setup.systemDark ? qsTr("dark") : qsTr("light"))
            : qsTr("Covers and artwork keep their own colors. The accent marks what you can act on.")
        role: "small"
        color: Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.35
    }

    SetupLibraryPreview {
        id: preview

        readonly property real room: step.bodyWidth - step.choicesWidth - 24
        readonly property real fit: Math.min(room / designWidth, (step.bodyHeight - 12) / designHeight)

        anchors.right: parent.right
        width: Math.round(designWidth * fit)
        height: Math.round(designHeight * fit)
    }
}
