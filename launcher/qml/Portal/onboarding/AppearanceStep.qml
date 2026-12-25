import QtQuick
import Portal
import Portal.Backend

// Light or dark, and an accent, tried on a live copy of the library.
SetupStep {
    id: step

    title: qsTr("How Portal looks")
    lead: qsTr("Both can be changed later in Settings. The preview is your own library.")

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
            text: Settings.theme === "system" ? (Qt.platform.os === "windows" ? qsTr("Portal follows Windows, which is set to %1 right now.") : qsTr("Portal follows your system, which is set to %1 right now.")).arg(Settings.dark ? qsTr("dark") : qsTr("light"))
                : qsTr("Covers and artwork keep their own colors. The accent color is used for buttons and selections.")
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
