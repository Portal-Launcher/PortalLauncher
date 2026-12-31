import QtQuick
import Portal

// What a page shows when it has nothing to list. Says why, and what to do next.
// There are two kinds, and they should not look alike. A place nobody has used
// yet gets a picture: the portal, or else a small island of blocks that goes
// with it (tools/dev/art/places.py draws them). A filter or a search that found nothing sets `quiet` and gets words
// only, because nothing is wrong and nothing needs selling.
Item {
    id: empty

    property string iconName: "box"
    property string title
    property string detail
    property bool quiet: false
    // Show the portal instead of the island. It sits on the page itself in
    // either look, with room around it for its glow to fade out.
    property bool art: false
    default property alias actions: actionRow.data

    readonly property string place: ({
        "chart-column": "chart", "message-circle": "messages", "message-square": "messages",
        "wifi-off": "bridge", "cloud-off": "bridge", "star": "star", "box": "chest",
        "package-open": "chest", "archive": "chest", "scroll-text": "book", "tag": "book",
        "map": "land", "users": "camp", "flag": "banner", "user-round": "stand",
        "history": "stand", "search-x": "dug", "ghost": "dug", "circle-alert": "broken",
        "server-crash": "broken", "hourglass": "glass", "check": "tidy"
    })[iconName] ?? "chest"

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
        // One of its pixels is two here, or whatever is nearest to that and still whole ones on this screen.
        Image {
            readonly property real pixel: Math.max(1, Math.round(2 * Screen.devicePixelRatio)) / Screen.devicePixelRatio

            visible: !empty.quiet && !empty.art
            anchors.horizontalCenter: parent.horizontalCenter
            source: visible ? Qt.resolvedUrl("../images/places/" + empty.place + ".png") : ""
            width: visible ? implicitWidth * pixel : 0
            height: visible ? implicitHeight * pixel : 0
            smooth: false
            Accessible.ignored: true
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
