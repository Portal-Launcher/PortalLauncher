import QtQuick
import Portal
import Portal.Backend

// Says which site a result comes from. When the project is on both, the
// second mark is drawn fainter: installs use the first one.
Item {
    id: mark

    property string source
    property string alsoOn: ""
    property real size: 14
    property bool labelled: false
    property color labelColor: Theme.textDim

    readonly property string tipText: alsoOn !== "" ? qsTr("From %1. Also on %2.").arg(Discover.sourceName(source)).arg(Discover.sourceName(alsoOn)) : qsTr("From %1").arg(Discover.sourceName(source))

    implicitWidth: row.implicitWidth
    implicitHeight: size

    Accessible.role: Accessible.StaticText
    Accessible.name: tipText

    function logo(which) {
        return "image://icon/" + (which === "curseforge" ? "flame" : "modrinth")
    }

    Row {
        id: row
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4

        Icon {
            visible: mark.source === "github"
            name: "folder-git-2"
            size: mark.size
            color: mark.labelColor
            anchors.verticalCenter: parent.verticalCenter
        }
        Image {
            visible: mark.source !== "github"
            width: mark.size
            height: mark.size
            source: mark.source !== "" && mark.source !== "github" ? mark.logo(mark.source) : ""
            sourceSize: Qt.size(32, 32)
            asynchronous: true
        }
        Image {
            visible: mark.alsoOn !== ""
            width: mark.size
            height: mark.size
            opacity: 0.4
            source: mark.alsoOn !== "" ? mark.logo(mark.alsoOn) : ""
            sourceSize: Qt.size(32, 32)
            asynchronous: true
        }
        Label {
            visible: mark.labelled
            text: Discover.sourceName(mark.source)
            role: "caption"
            color: mark.labelColor
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    HoverHandler {
        id: hover
    }
    Tip {
        text: mark.tipText
        shown: hover.hovered
    }
}
