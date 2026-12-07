import QtQuick
import Portal
import Portal.Backend

// Stands beside the page title while something changed here only counts from
// Portal's next start, and offers that start. Each such row says it too; this
// is the one place that sums them up, so nothing waits unnoticed.
Rectangle {
    id: notice

    readonly property var names: SettingsUi.restartKeys.map(key => SettingsUi.restartNames[key] ?? key)

    implicitWidth: Math.min(maxWidth, row.implicitWidth + 24)
    implicitHeight: 40
    radius: Theme.radius
    color: Theme.raised

    property real maxWidth: 600

    Accessible.role: Accessible.AlertMessage
    Accessible.name: words.text

    Row {
        id: row
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "rotate-cw"
            size: 15
            color: Theme.accentText
        }
        Label {
            id: words
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, notice.maxWidth - 24 - 25 - restart.width - 20)
            text: notice.names.length === 1 ? qsTr("%1 changes when Portal starts again").arg(notice.names[0])
                                            : qsTr("%1 changes wait for Portal to start again: %2").arg(notice.names.length).arg(notice.names.join(", "))
            role: "small"
            color: Theme.text
            elide: Text.ElideRight
        }
        Button {
            id: restart
            objectName: "settingsRestart"
            anchors.verticalCenter: parent.verticalCenter
            size: "sm"
            text: qsTr("Restart now")
            tip: qsTr("Portal closes and opens again. A game that is running keeps it from restarting.")
            onClicked: Settings.restart()
        }
    }
}
