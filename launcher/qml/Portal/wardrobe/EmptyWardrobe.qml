import QtQuick
import Portal
import Portal.Skin

// What the skins tab shows with nothing saved: the bare pedestal with a ghost
// of the default figure standing on it, and the ways to put a skin there.
// Two pictures drawn by the stage's renderer, so it costs two draws.
Item {
    id: empty

    property string title
    property string detail
    default property alias actions: actionRow.data

    readonly property int sceneWidth: 232
    readonly property int sceneHeight: 196

    implicitHeight: column.implicitHeight
    implicitWidth: 420

    function picture(figure) {
        return SkinStills.url({
            mannequin: figure ? Theme.textDim : undefined,
            width: empty.sceneWidth,
            height: empty.sceneHeight,
            yaw: 28,
            pitch: 9,
            floor: true,
            pedestal: !figure,
            figure: figure,
            shadow: false,
            floorColor: Theme.raised,
            floorSideColor: Theme.dark ? Theme.surface : Theme.pressed,
            floorLineColor: Theme.lineStrong
        })
    }

    Column {
        id: column
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 420)
        spacing: 0

        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: empty.sceneWidth
            height: empty.sceneHeight

            Image {
                anchors.fill: parent
                asynchronous: true
                sourceSize: Qt.size(empty.sceneWidth, empty.sceneHeight)
                source: empty.picture(false)
            }
            Image {
                anchors.fill: parent
                asynchronous: true
                sourceSize: Qt.size(empty.sceneWidth, empty.sceneHeight)
                source: empty.picture(true)
                opacity: 0.38
            }
        }
        Item { width: 1; height: 14 }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: empty.title
            role: "heading"
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Item { width: 1; height: 8 }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: empty.detail
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.35
        }
        Item { width: 1; height: 22 }
        Row {
            id: actionRow
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10
        }
    }
}
