import QtQuick
import QtQuick.Effects
import Portal
import Portal.Backend

// Floats at the foot of the settings column while something changed here only
// counts from Portal's next start, and offers that start. Each such row says it
// too; this is the one place that sums them up, so nothing waits unnoticed.
Item {
    id: notice

    property real maxWidth: 600
    readonly property var names: SettingsUi.restartKeys.map(key => SettingsUi.restartNames[key] ?? key)

    implicitWidth: Math.min(maxWidth, row.implicitWidth + 26)
    implicitHeight: 46

    Accessible.role: Accessible.AlertMessage
    Accessible.name: words.text

    RectangularShadow {
        anchors.fill: panel
        offset.y: 10
        radius: panel.radius
        blur: 28
        color: Theme.shadowLow
    }
    Rectangle {
        id: panel
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.raised
        border.width: 1
        border.color: Theme.lineStrong
    }

    Row {
        id: row
        x: 14
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "rotate-cw"
            size: 16
            color: Theme.accentText
        }
        Label {
            id: words
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, notice.maxWidth - 26 - 26 - restart.width - 20)
            text: notice.names.length === 1 ? qsTr("%1 changes when Portal starts again").arg(notice.names[0])
                                            : qsTr("%1 changes wait for a restart: %2").arg(notice.names.length).arg(notice.names.join(", "))
            role: "strong"
            elide: Text.ElideRight
        }
        Button {
            id: restart
            objectName: "settingsRestart"
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            variant: "primary"
            text: qsTr("Restart now")
            tip: qsTr("Portal closes and opens again. A game that is running keeps it from restarting.")
            onClicked: Settings.restart()
        }
    }
}
