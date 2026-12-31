import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "DiscoverUtil.js" as Util

// The contents tab of a modpack: every project the version an install takes is
// built from, as its site lists them, the best known first. Each opens its own page.
Item {
    id: tab

    required property Item host
    property var hit: null
    property var contents: ({ state: "none", count: 0, items: [] })
    property int gutter: 28

    readonly property var items: contents.items || []
    readonly property var kinds: {
        const out = {}
        for (const item of items)
            out[item.type] = (out[item.type] || 0) + 1
        return out
    }
    readonly property string summary: {
        const parts = []
        const words = { mod: n => qsTr("%Ln mods", "", n), resourcepack: n => qsTr("%Ln resource packs", "", n),
                        shader: n => qsTr("%Ln shaders", "", n), datapack: n => qsTr("%Ln data packs", "", n) }
        for (const key of ["mod", "resourcepack", "shader", "datapack"]) {
            if (kinds[key])
                parts.push(words[key](kinds[key]))
        }
        return parts.join("  /  ")
    }
    // How the player stands to what is inside, where they have an opinion on some of it.
    readonly property string known: {
        if (Reviews.revision < 0 || !Reviews.thumbs || contents.state !== "ready")
            return ""
        let yes = 0, no = 0
        for (const item of items) {
            const answer = Reviews.mine({ id: item.id, type: item.type }).answer || 0
            yes += answer > 1 ? 1 : 0
            no += answer === 1 ? 1 : 0
        }
        return yes > 0 && no > 0 ? qsTr("You recommend %1 of these and don't recommend %2").arg(yes).arg(no)
            : yes > 0 ? qsTr("You recommend %1 of these").arg(yes) : no > 0 ? qsTr("You don't recommend %1 of these").arg(no) : ""
    }
    readonly property real usable: width - gutter * 2
    readonly property int columns: Math.max(1, Math.floor((usable + 12) / (300 + 12)))
    readonly property real cellWidth: Math.floor((usable + 12) / columns)

    Item {
        id: bar
        x: tab.gutter
        width: tab.usable
        height: 34

        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            text: tab.contents.state === "ready" ? [tab.summary, tab.known].filter(t => t !== "").join(", ") : tab.contents.state === "error" ? "" : qsTr("Reading what is inside")
            role: "meta"
            color: Theme.textDim
        }
        Label {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: tab.contents.versionNumber !== undefined && tab.contents.versionNumber !== ""
            text: qsTr("In %1").arg(tab.contents.versionNumber || "")
            role: "meta"
            color: Theme.textDim
        }
    }

    // Waiting for the names.
    Flow {
        visible: tab.contents.state === "loading"
        x: tab.gutter
        y: bar.height + 8
        width: tab.usable + 12
        spacing: 12
        clip: true
        height: tab.height - y

        Repeater {
            model: tab.contents.state === "loading" ? Math.min(tab.contents.count, tab.columns * 6) : 0
            Skeleton {
                width: tab.cellWidth - 12
                height: 60
                radius: Theme.radiusLg
            }
        }
    }

    EmptyState {
        visible: tab.contents.state === "error"
        anchors.centerIn: parent
        iconName: "wifi-off"
        title: qsTr("Can't read what is inside")
        detail: qsTr("Modrinth did not answer. The pack itself can still be installed.")

        Button {
            objectName: "packContentsRetry"
            iconName: "refresh-cw"
            text: qsTr("Try again")
            onClicked: Discover.retryPackContents()
        }
    }

    GridView {
        id: grid
        objectName: "packContents"
        visible: tab.contents.state === "ready"
        x: tab.gutter
        y: bar.height + 8
        width: tab.width - x
        height: tab.height - y
        cellWidth: tab.cellWidth
        cellHeight: 60 + 12
        clip: true
        model: tab.items
        reuseItems: true
        cacheBuffer: 400
        bottomMargin: 40
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: true
        highlightFollowsCurrentItem: false

        Accessible.role: Accessible.List
        Accessible.name: qsTr("What is inside")

        SmoothWheel {
            flickable: grid
        }
        ScrollBar.vertical: ScrollBar {}

        Keys.onReturnPressed: if (currentIndex >= 0) tab.host.showProject(tab.items[currentIndex].id)
        Keys.onEnterPressed: if (currentIndex >= 0) tab.host.showProject(tab.items[currentIndex].id)
        Keys.onPressed: event => {
            if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier) && currentIndex >= 0) {
                Favorites.toggle(tab.items[currentIndex].id)
                event.accepted = true
            } else if (event.key === Qt.Key_Menu && currentItem) {
                // The star's lists, which the keyboard does not stop on.
                currentItem.offerLists()
                event.accepted = true
            }
        }

        delegate: Item {
            id: cell

            required property var modelData
            required property int index

            readonly property bool hot: cellHover.hovered
            readonly property bool current: GridView.isCurrentItem && grid.activeFocus

            function offerLists() {
                star.openLists()
            }

            width: grid.cellWidth
            height: grid.cellHeight

            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.title

            Rectangle {
                id: plate
                width: parent.width - 12
                height: 60
                radius: Theme.radiusLg
                color: cell.hot ? Theme.raised : Theme.surface
                border.width: 1
                border.color: cell.current ? Theme.accent : cell.hot ? Theme.lineStrong : Theme.line

                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
                FocusRing {
                    visible: cell.current
                    ringRadius: Theme.radiusLg
                }
            }
            HoverHandler {
                id: cellHover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                onTapped: tab.host.showProject(cell.modelData.id)
            }

            DiscoverIcon {
                x: 12
                anchors.verticalCenter: plate.verticalCenter
                size: 36
                source: cell.modelData.icon
                name: cell.modelData.title
            }
            Label {
                x: 60
                y: 11
                width: plate.width - x - 12 - kind.width - star.width
                text: cell.modelData.title
                role: "strong"
                font.weight: Font.DemiBold
            }
            // What the pack is built on is often what a player wants in their own instances too.
            FavoriteStar {
                id: star
                objectName: "contentsStar"
                anchors.right: plate.right
                anchors.rightMargin: 6
                anchors.verticalCenter: plate.verticalCenter
                glyphSize: 15
                key: cell.modelData.id
                name: cell.modelData.title
                reveal: cell.hot || cell.current
            }
            Label {
                id: kind
                anchors.right: star.left
                anchors.rightMargin: 4
                y: 13
                visible: cell.modelData.type !== "mod"
                width: visible ? implicitWidth : 0
                text: cell.modelData.type === "resourcepack" ? qsTr("Resource pack") : cell.modelData.type === "shader" ? qsTr("Shader") : cell.modelData.type === "datapack" ? qsTr("Data pack") : ""
                role: "meta"
                color: Theme.textDim
            }
            // Your own answer, or everybody's: what is inside, with an opinion.
            RatingMark {
                id: rated
                objectName: "contentsRating"
                anchors.right: star.left
                anchors.rightMargin: 4
                y: 32
                hit: ({ id: cell.modelData.id, type: cell.modelData.type })
                ink: Reviews.revision >= 0 && Reviews.mine(hit).answer > 0 ? Theme.accentText : Theme.textMuted
                inkSoft: ink === Theme.accentText ? ink : Theme.textDim
            }
            Label {
                x: 60
                y: 31
                width: plate.width - x - 12 - star.width - (rated.visible ? rated.width + 8 : 0)
                text: cell.modelData.summary
                role: "small"
                color: Theme.textMuted
            }
        }
    }
}
