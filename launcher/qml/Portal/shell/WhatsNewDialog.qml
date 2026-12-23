import QtQuick
import Portal
import Portal.Backend

// What an update brought, or what the next one will bring. Everything that was skipped on the way is here too, newest first.
Dialog {
    id: dialog

    property bool next: false
    property var releases: []

    // "": the last update. "next": the one that waits. Otherwise a version.
    function begin(which) {
        next = which === "next"
        releases = next ? PortalUpdate.nextNews : which.length > 0 ? PortalUpdate.history.filter(r => r.version === which) : PortalUpdate.news
        // Asked for by hand, with no update to speak of: this version, and the ones before it.
        if (which.length === 0 && releases.length === 0)
            releases = PortalUpdate.history.slice(0, 3)
        if (releases.length > 0)
            open()
        else
            App.openExternal(PortalUpdate.notesUrl.length > 0 ? PortalUpdate.notesUrl : "https://portallauncher.com/changelog")
    }

    objectName: "whatsNew"
    title: releases.length > 0 ? qsTr("What's new in Portal %1").arg(releases[0].version) : ""
    subtitle: releases.length === 0 ? "" : releases.length > 1 ? qsTr("%1. The versions before it are below.").arg(releases[0].date) : releases[0].date
    width: Math.min(620, roomWide - 48)

    onOpened: closeButton.forceActiveFocus()

    Repeater {
        model: dialog.releases

        Column {
            id: version
            required property var modelData
            required property int index

            width: parent.width
            topPadding: index > 0 ? 22 : 0
            spacing: 14

            Rectangle {
                visible: version.index > 0
                width: parent.width
                height: 1
                color: Theme.line
            }
            Row {
                visible: version.index > 0
                spacing: 10
                Label {
                    id: name
                    text: qsTr("Portal %1").arg(version.modelData.version)
                    role: "title"
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                Label {
                    anchors.baseline: name.baseline
                    text: version.modelData.date
                    role: "small"
                    color: Theme.textDim
                }
            }
            ReleaseNotes {
                width: parent.width
                release: version.modelData
                leads: !dialog.next
                onNavigate: (page, args) => {
                    dialog.close()
                    App.navigateRequested(page, args)
                }
            }
        }
    }

    actions: [
        Button {
            id: closeButton
            objectName: "whatsNewClose"
            text: qsTr("Close")
            onClicked: dialog.close()
        }
    ]
}
