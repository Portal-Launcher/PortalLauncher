import QtQuick
import Portal

// What the window says while something it can use is dragged over it: the window dims,
// a lit edge marks where it can land, and the one thing letting go will do is named.
// Drawn above everything but takes no input; WayInDrop does the work.
Item {
    id: veil

    property var seen: ({})
    readonly property bool shown: seen.kind !== undefined && seen.kind.length > 0
    // Kept while it fades, so the words do not go blank on the way out.
    property var said: ({})

    // Read from seen itself: `shown` may not have caught up yet when this runs.
    onSeenChanged: {
        if (seen.kind !== undefined && seen.kind.length > 0) {
            said = seen
            arrive.restart()
        }
    }

    readonly property string kindWords: {
        switch (said.kind) {
        case "invite": return qsTr("Invite link")
        case "friend": return qsTr("Friend link")
        case "instance": return qsTr("Instance link")
        case "modpack": return qsTr("Modrinth modpack")
        case "project": return qsTr("Modrinth project")
        case "version": return qsTr("Modrinth version")
        case "shareCode": return qsTr("CurseForge share code")
        case "packFile": return qsTr("Pack file")
        case "packUrl": return qsTr("Pack address")
        case "curseforge": return qsTr("CurseForge page")
        case "github": return qsTr("GitHub repository")
        }
        return ""
    }

    visible: opacity > 0
    opacity: shown ? 1 : 0

    Behavior on opacity {
        NumberAnimation { duration: Theme.fast }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.scrim
    }

    // The lit edge: where it can land is the whole window.
    Rectangle {
        anchors.fill: parent
        anchors.margins: 14
        radius: Theme.radiusXl
        color: "transparent"
        border.width: 2
        border.color: Theme.accentLine
    }

    Column {
        id: words
        anchors.centerIn: parent
        width: Math.min(parent.width - 120, 760)
        spacing: 14
        transform: Translate {
            id: lift
            y: 0
        }

        Icon {
            anchors.horizontalCenter: parent.horizontalCenter
            name: veil.said.icon || "download"
            size: 30
            color: Theme.accentText
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: veil.said.hint || ""
            role: "display"
            color: Theme.text
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: veil.kindWords.length > 0 ? qsTr("%1, drop to start").arg(veil.kindWords) : ""
            role: "meta"
            color: Theme.textMuted
        }
    }

    // Arriving: the words rise into place as the veil comes up.
    NumberAnimation {
        id: arrive
        target: lift
        property: "y"
        from: Theme.rise
        to: 0
        duration: Theme.normal
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }
}
