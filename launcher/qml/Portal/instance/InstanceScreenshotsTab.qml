import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format

// Every screenshot taken in this instance, as a gallery.
FocusScope {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property var shots: host.detail.screenshots
    readonly property real scrollY: list.visible ? list.contentY - list.originY + list.topMargin : 0

    readonly property int barHeight: 62
    readonly property int gap: 12
    readonly property int columns: Math.max(2, Math.floor((host.usable + gap) / (228 + gap)))
    readonly property real tileWidth: Math.floor((host.usable - (columns - 1) * gap) / columns)
    readonly property real tileHeight: Math.round(tileWidth * 9 / 16)
    readonly property var rows: {
        const out = []
        const all = shots.all
        for (let i = 0; i < all.length; i += columns)
            out.push({ start: i, items: all.slice(i, i + columns) })
        return out
    }
    property int cursor: -1

    function move(delta) {
        const n = shots.all.length
        if (n === 0)
            return
        cursor = Math.max(0, Math.min(n - 1, (cursor < 0 ? 0 : cursor + delta)))
        list.positionViewAtIndex(Math.floor(cursor / columns), ListView.Contain)
    }

    ListView {
        id: list
        objectName: "shotList"
        anchors.fill: parent
        visible: tab.shots.all.length > 0
        topMargin: tab.host.fullInset + tab.barHeight
        bottomMargin: 28
        model: tab.rows
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        cacheBuffer: 400
        activeFocusOnTab: true
        keyNavigationEnabled: false
        focus: true

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Screenshots")

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + tab.barHeight + 3
        }

        Keys.onPressed: event => {
            switch (event.key) {
            case Qt.Key_Right: tab.move(1); break
            case Qt.Key_Left: tab.move(-1); break
            case Qt.Key_Down: tab.move(tab.columns); break
            case Qt.Key_Up: tab.move(-tab.columns); break
            case Qt.Key_Return:
            case Qt.Key_Enter:
            case Qt.Key_Space:
                if (tab.cursor < 0)
                    return
                tab.host.showShot(tab.cursor)
                break
            default:
                return
            }
            event.accepted = true
        }

        delegate: Item {
            id: rowItem

            required property var modelData

            width: list.width
            height: tab.tileHeight + tab.gap

            Row {
                x: tab.host.gutter
                spacing: tab.gap

                Repeater {
                    model: tab.columns

                    Item {
                        id: tile
                        objectName: "shotTile"
                        required property int index
                        readonly property var shot: rowItem.modelData.items[index] ?? null
                        readonly property int position: rowItem.modelData.start + index
                        readonly property bool hot: tileHover.hovered
                        readonly property bool current: tab.cursor === position && list.activeFocus

                        width: tab.tileWidth
                        height: tab.tileHeight
                        visible: shot !== null
                        scale: tileTap.pressed ? Theme.pressScaleLarge : 1

                        Accessible.role: Accessible.Button
                        Accessible.name: shot ? qsTr("Screenshot %1").arg(shot.name) : ""

                        Behavior on scale {
                            NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
                        }

                        HoverHandler {
                            id: tileHover
                            cursorShape: Qt.PointingHandCursor
                        }
                        TapHandler {
                            id: tileTap
                            gesturePolicy: TapHandler.ReleaseWithinBounds
                            onTapped: {
                                tab.cursor = tile.position
                                tab.host.showShot(tile.position)
                            }
                        }

                        Cover {
                            anchors.fill: parent
                            radius: Theme.radius
                            source: tile.shot ? tile.shot.thumbnail : ""
                            decodeSize: Qt.size(384, 216)
                            zoom: tile.hot ? Theme.artZoom : 1
                            scrim: tile.hot ? 0.7 : 0

                            Behavior on zoom {
                                NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                            }
                            Behavior on scrim {
                                NumberAnimation { duration: Theme.normal }
                            }
                        }
                        Rectangle {
                            anchors.fill: parent
                            radius: Theme.radius
                            color: "transparent"
                            border.width: tile.current ? 2 : 0
                            border.color: Theme.accent
                        }

                        Loader {
                            anchors.fill: parent
                            active: tile.hot && tile.shot !== null
                            sourceComponent: Item {
                                Label {
                                    x: 10
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 8
                                    width: parent.width - 20
                                    text: tile.shot ? Format.ago(tile.shot.taken) + (tile.shot.world.length > 0 ? "  /  " + tile.shot.world : "") : ""
                                    role: "caption"
                                    color: Theme.onArt
                                }
                                IconButton {
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 6
                                    extent: 30
                                    iconName: "image"
                                    onImage: true
                                    tip: qsTr("Use as cover")
                                    onClicked: tab.shots.useAsCover(tile.shot)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // An empty frame where the first one lands, with the key that takes it.
    EmptyList {
        objectName: "noScreenshots"
        visible: tab.shots.all.length === 0
        x: tab.host.gutter
        y: tab.host.fullInset + tab.barHeight
        width: tab.tileWidth
        height: tab.tileHeight
        radius: Theme.radius
        stacked: true
        keyCap: "F2"
        text: qsTr("Press it in game")

        Button {
            size: "sm"
            iconName: "play"
            text: qsTr("Play")
            onClicked: Library.launch(tab.inst)
        }
    }

    Rectangle {
        y: tab.host.inset
        width: parent.width
        height: tab.barHeight
        color: Theme.window

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: tab.scrollY > 2 ? 1 : 0
        }
        Label {
            x: tab.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            // The key is said once: by the empty frame when there is one, here when there is not.
            text: tab.shots.all.length === 0 ? qsTr("No screenshots")
                : Format.count(tab.shots.all.length, qsTr("1 screenshot"), qsTr("%1 screenshots")) + "  /  " + qsTr("F2 takes one in game")
            color: Theme.textMuted
        }
        Button {
            anchors.right: parent.right
            anchors.rightMargin: tab.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            iconName: "folder-open"
            text: qsTr("Open folder")
            onClicked: tab.shots.openFolder()
        }
    }
}
