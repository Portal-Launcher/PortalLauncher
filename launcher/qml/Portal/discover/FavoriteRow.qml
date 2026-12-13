import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// One favorite in the Favorites place: what it is, the lists it is in, and what
// it is to the instance Discover is aimed at (or where it is installed when no
// instance is). Drawn from what was saved, so it shows whole with no network.
Item {
    id: row

    required property Item host
    property string key: ""
    property string title: ""
    property string author: ""
    property string summary: ""
    property string type: "mod"
    property string icon: ""
    property bool gone: false
    property var lists: []
    property bool known: true
    property string former: ""
    property bool current: false

    signal opened()
    signal clicked()

    function listsAt() {
        star.openLists()
    }

    readonly property bool hot: hover.hovered || current
    readonly property var hit: Favorites.revision >= 0 && !gone ? (Favorites.hitFor(key) || null) : null
    readonly property var status: Favorites.revision >= 0 && Discover.revision >= 0 ? Favorites.statusFor(key, host.contextId) : ({ state: "" })
    readonly property var places: host.contextId === "" && type !== "modpack" && Discover.revision >= 0 && !gone ? Favorites.installedIn(key) : []
    readonly property bool faded: gone || status.state === "incompatible"
    readonly property real actionWidth: width < 760 ? 156 : 190
    readonly property real textLeft: 72
    readonly property real textWidth: Math.max(80, width - textLeft - actionWidth - 64)

    implicitHeight: 84

    Accessible.role: Accessible.ListItem
    Accessible.name: title
    Accessible.description: [row.kindWord, row.whereText, row.gone ? row.status.reason : ""].filter(t => t !== "").join(". ")
    Accessible.onPressAction: row.opened()

    readonly property string kindWord: ({ mod: qsTr("Mod"), resourcepack: qsTr("Resource pack"), shader: qsTr("Shader"), datapack: qsTr("Data pack"), modpack: qsTr("Modpack") })[type] || ""
    readonly property string listWords: Favorites.revision >= 0 ? lists.map(id => Favorites.listName(id)).filter(n => n !== "").join(", ") : ""
    readonly property string whereText: {
        if (places.length === 0)
            return host.contextId === "" && type !== "modpack" && !gone ? qsTr("Not in any instance") : ""
        const names = places.map(p => p.name)
        if (names.length === 1)
            return qsTr("In %1").arg(names[0])
        if (names.length === 2)
            return qsTr("In %1 and %2").arg(names[0]).arg(names[1])
        return qsTr("In %1 and %2 more").arg(names[0]).arg(names.length - 1)
    }

    DiscoverCardState {
        id: card
        hit: row.hit
        contextId: row.host.contextId
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }

    Rectangle {
        id: body
        width: parent.width
        height: parent.height - 8
        radius: Theme.radiusLg
        color: row.hot ? Theme.raised : Theme.surface
        border.width: 1
        border.color: row.current ? Theme.accent : row.hot ? Theme.lineStrong : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: row.current
            ringRadius: Theme.radiusLg
        }
    }
    MouseArea {
        anchors.fill: body
        onClicked: {
            row.clicked()
            if (!row.gone)
                row.opened()
        }
    }

    DiscoverIcon {
        x: 14
        anchors.verticalCenter: body.verticalCenter
        size: 46
        source: row.icon
        name: row.title
        opacity: row.faded ? 0.5 : 1
    }

    Label {
        id: name
        x: row.textLeft
        y: 12
        width: Math.min(implicitWidth, row.textWidth - Math.min(by.implicitWidth, 120) - 10)
        text: row.title
        role: "strong"
        font.weight: Font.DemiBold
        color: row.faded ? Theme.textMuted : Theme.text
    }
    Label {
        id: by
        anchors.left: name.right
        anchors.leftMargin: 8
        anchors.baseline: name.baseline
        width: Math.max(0, Math.min(implicitWidth, row.textWidth - name.width - 10))
        visible: row.author !== ""
        text: qsTr("by %1").arg(row.author)
        role: "small"
        color: Theme.textDim
    }
    Label {
        x: row.textLeft
        y: 33
        width: row.textWidth
        // Found by the name it had before the site renamed it: that name is what was typed.
        text: row.former !== "" ? qsTr("Was called %1").arg(row.former) : row.summary !== "" ? row.summary : row.known ? "" : row.gone ? qsTr("Starred from a file; the site took it down before it was read") : qsTr("Starred from a file; its page has not been read yet")
        role: "small"
        color: Theme.textMuted
    }
    Label {
        x: row.textLeft
        y: 53
        width: row.textWidth
        textFormat: Text.StyledText
        role: "caption"
        color: Theme.textDim
        text: {
            const parts = [row.kindWord]
            if (row.listWords !== "")
                parts.push("<font color=\"" + Theme.accentText + "\">" + row.listWords.replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</font>")
            if (row.whereText !== "")
                parts.push(row.whereText.replace(/&/g, "&amp;").replace(/</g, "&lt;"))
            return parts.join("&nbsp;&nbsp; ")
        }
    }

    // What it is to the instance, and the one thing to do about it.
    Item {
        anchors.right: star.left
        anchors.rightMargin: 10
        y: 13
        width: row.actionWidth
        height: 56

        DiscoverAction {
            visible: !row.gone && row.known
            width: parent.width
            buttonWidth: Math.min(parent.width, 150)
            card: card
            captionLines: 1
            // Where it is installed is said by name on the left; the count would say it twice.
            captioned: card.kind !== "pick"
            emphasized: row.hot
            buttonText: card.kind === "pick" ? qsTr("Add to") : card.kind === "install" && !card.pack ? qsTr("Add") : card.buttonText
            onInstallRequested: anchor => row.host.install(row.hit, anchor)
        }

        // Taken down, or never read: said plainly, with the one way out.
        Column {
            visible: row.gone || !row.known
            anchors.right: parent.right
            spacing: 4

            Button {
                anchors.right: parent.right
                size: "sm"
                variant: "secondary"
                iconName: row.gone ? "trash-2" : "refresh-cw"
                text: row.gone ? qsTr("Remove") : qsTr("Check")
                onClicked: row.gone ? Favorites.remove(row.key) : Favorites.refresh(true)
            }
            Label {
                anchors.right: parent.right
                width: Math.min(implicitWidth, row.actionWidth)
                horizontalAlignment: Text.AlignRight
                text: row.gone ? (row.status.reason || "") : Favorites.refreshState === "checking" ? qsTr("Checking") : Favorites.refreshState === "offline" ? qsTr("Sites can't be reached") : qsTr("Not checked yet")
                role: "caption"
                color: row.gone ? Theme.danger : Theme.textDim
            }
        }
    }

    FavoriteStar {
        id: star
        objectName: "favoriteRowStar"
        anchors.right: body.right
        anchors.rightMargin: 10
        y: 14
        key: row.key
        name: row.title
        glyphSize: 17
        // The list takes the keys for its rows (Ctrl D, Delete, the Menu key); a stop per star would be noise.
        focusPolicy: Qt.NoFocus
    }
}
