import QtQuick
import Portal

// What a page shows when it has nothing to list. Says why, and what to do next.
// There are two kinds, and they should not look alike. A place nobody has used
// yet gets a picture: the portal, or else its own icon large and in pixels
// (PixelPictures.js). A filter or a search that found nothing sets `quiet` and
// gets words only, because nothing is wrong and nothing needs selling.
Item {
    id: empty

    property string iconName: "box"
    property string title
    property string detail
    property bool quiet: false
    // Show the portal instead of the icon. It sits on the page itself in
    // either look, with room around it for its glow to fade out.
    property bool art: false
    default property alias actions: actionRow.data

    implicitHeight: column.implicitHeight
    implicitWidth: 420

    Column {
        id: column
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 420)
        spacing: 0

        Loader {
            active: empty.art
            visible: active
            anchors.horizontalCenter: parent.horizontalCenter
            width: active ? Math.min(column.width, 300) : 0
            height: active ? 236 : 0
            sourceComponent: PortalArt {
                fill: 0.62
            }
        }
        Loader {
            active: !empty.quiet && !empty.art
            visible: active
            anchors.horizontalCenter: parent.horizontalCenter
            sourceComponent: PixelPicture {
                name: empty.iconName
            }
        }
        Item { width: 1; height: empty.quiet ? 0 : 20 }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: empty.title
            role: empty.quiet ? "title" : "heading"
            color: empty.quiet ? Theme.textMuted : Theme.text
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        Item { width: 1; height: empty.quiet ? 4 : 8 }
        Label {
            // A sentence a little too long for one line breaks near its middle, not before its last word.
            readonly property bool twoLines: implicitWidth > parent.width && implicitWidth < parent.width * 1.6

            visible: text.length > 0
            anchors.horizontalCenter: parent.horizontalCenter
            width: twoLines ? Math.min(parent.width, Math.ceil(implicitWidth * 0.58)) : parent.width
            horizontalAlignment: Text.AlignHCenter
            text: empty.detail
            color: empty.quiet ? Theme.textDim : Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.35
        }
        Item { width: 1; height: actionRow.children.length > 0 ? (empty.quiet ? 14 : 22) : 0 }
        Row {
            id: actionRow
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 10
        }
    }
}
