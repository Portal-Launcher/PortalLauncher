import QtQuick
import Portal
import Portal.Backend

// The results beside an open project, on a window wide enough to keep them:
// the same list the project was opened from, with the open one marked. A click
// puts another result on the sheet without going back to the list.
Item {
    id: strip

    required property Item host

    readonly property int current: host.nearIndex

    Accessible.role: Accessible.List
    Accessible.name: qsTr("Results")

    Rectangle {
        anchors.fill: parent
        color: Theme.window
    }

    Label {
        id: heading
        x: 20
        y: 20
        width: parent.width - 32
        text: strip.host.nearMode === "results" && strip.host.appliedQuery !== "" ? qsTr("Results for “%1”").arg(strip.host.appliedQuery) : strip.host.typeLabel
        role: "group"
        color: Theme.textMuted
    }

    ListView {
        id: list
        objectName: "sheetStrip"
        x: 8
        y: 52
        width: parent.width - 12
        height: parent.height - y
        clip: true
        // The results themselves, so more of them arriving adds rows and moves nothing.
        model: strip.host.nearMode === "results" ? Discover.results : strip.host.nearList
        boundsBehavior: Flickable.StopAtBounds
        bottomMargin: 16
        spacing: 2
        cacheBuffer: 300

        // The open one is kept in view as the sheet steps through the list.
        function follow() {
            if (strip.current >= 0 && strip.current < count)
                positionViewAtIndex(strip.current, ListView.Contain)
        }
        onModelChanged: Qt.callLater(follow)
        onVisibleChanged: if (visible) Qt.callLater(follow)

        onContentYChanged: {
            if (strip.host.nearMode === "results" && Discover.hasMore && !Discover.loadingMore && contentY + height > contentHeight - 400)
                Discover.loadMore()
        }

        SmoothWheel {
            flickable: list
        }

        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            id: entry

            required property int index

            // Read again when the list behind it changes.
            readonly property var hit: strip.host.nearCount >= 0 ? strip.host.nearAt(index) : null
            readonly property bool open: index === strip.current

            width: list.width - 8
            height: 54

            Accessible.role: Accessible.ListItem
            Accessible.name: hit ? hit.title : ""
            Accessible.onPressAction: if (hit) strip.host.stepTo(hit)

            Rectangle {
                anchors.fill: parent
                radius: Theme.radius
                color: entry.open ? Theme.raised : spot.hovered ? Theme.hover : "transparent"
                border.width: entry.open ? 1 : 0
                border.color: Theme.accentLine

                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
            }
            // The mark of the one that is open.
            Rectangle {
                visible: entry.open
                x: 0
                y: 12
                width: 3
                height: parent.height - 24
                radius: 1.5
                color: Theme.accent
            }
            HoverHandler {
                id: spot
                cursorShape: Qt.PointingHandCursor
            }
            DiscoverAhead {
                id: ahead
                hit: entry.open ? null : entry.hit
                contextId: strip.host.contextId
                hovered: spot.hovered
            }
            MouseArea {
                anchors.fill: parent
                onPressed: if (!entry.open) ahead.press()
                onClicked: if (entry.hit && !entry.open) strip.host.stepTo(entry.hit)
            }

            DiscoverIcon {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                size: 34
                source: entry.hit ? entry.hit.icon : ""
                name: entry.hit ? entry.hit.title : ""
            }
            Label {
                x: 56
                y: 9
                width: parent.width - x - 10
                text: entry.hit ? entry.hit.title : ""
                role: "strong"
                color: entry.open ? Theme.text : Theme.textMuted
            }
            Label {
                x: 56
                y: 29
                width: parent.width - x - 10
                text: entry.hit ? entry.hit.author : ""
                role: "small"
                color: Theme.textDim
            }
        }
    }

    Connections {
        target: strip.host
        function onNearIndexChanged() {
            Qt.callLater(list.follow)
        }
    }

    // Where the strip ends and the sheet begins.
    Rectangle {
        anchors.right: parent.right
        width: 1
        height: parent.height
        color: Theme.line
    }
}
