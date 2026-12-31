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
        // The shelf it came from on the front page, the search otherwise.
        text: strip.host.nearMode === "list" && strip.host.nearTitle !== "" ? strip.host.nearTitle
            : strip.host.nearMode === "results" && strip.host.appliedQuery !== "" ? qsTr("Results for “%1”").arg(strip.host.appliedQuery) : strip.host.typeLabel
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
        cacheBuffer: 120
        // The keyboard can come here with Tab; Up and Down then go through the list.
        activeFocusOnTab: true
        keyNavigationEnabled: false
        currentIndex: strip.current
        highlightFollowsCurrentItem: true
        highlightMoveDuration: Theme.normal
        highlightMoveVelocity: -1
        highlightResizeDuration: 0
        // At the first and the last result a controller's arrow goes on, to Close above or what is below.
        Keys.onUpPressed: event => event.accepted = strip.host.step(-1) || !Pad.active
        Keys.onDownPressed: event => event.accepted = strip.host.step(1) || !Pad.active

        // The mark of the one that is open, sliding from the last one to it.
        highlight: Item {
            width: list.width - 8
            height: 54

            Rectangle {
                anchors.fill: parent
                radius: Theme.radius
                color: Theme.raised
                border.width: 1
                border.color: Theme.accentLine
            }
            Rectangle {
                y: 12
                width: 3
                height: parent.height - 24
                radius: 1.5
                color: Theme.accent
            }
        }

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
            // What the rest of Discover knows about it, for the place it would go to.
            readonly property string target: hit && hit.type !== "modpack" ? strip.host.contextId : ""
            readonly property var job: Discover.queue.length > 0 && Discover.revision >= 0 && hit ? Discover.jobFor(hit.id, target) : null
            readonly property string state: {
                if (job !== null && (job.phase === "queued" || job.phase === "working" || job.phase === "failed"))
                    return job.phase
                const info = Discover.revision >= 0 && hit ? Discover.status(hit.id, target, hit.type) : null
                return info && (info.state === "installed" || info.state === "update") ? info.state : ""
            }

            width: list.width - 8
            height: 54
            scale: mouse.pressed ? Theme.pressScaleLarge : 1

            Behavior on scale {
                NumberAnimation { duration: Theme.instant }
            }

            Accessible.role: Accessible.ListItem
            Accessible.name: !hit ? "" : state === "installed" ? qsTr("%1, installed").arg(hit.title)
                : state === "update" ? qsTr("%1, update waiting").arg(hit.title)
                : state === "queued" || state === "working" ? qsTr("%1, installing").arg(hit.title) : hit.title
            Accessible.selected: open
            Accessible.onPressAction: if (hit) strip.host.stepTo(hit)

            Rectangle {
                anchors.fill: parent
                radius: Theme.radius
                color: mouse.containsMouse && !entry.open ? Theme.hover : "transparent"

                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
            }
            DiscoverAhead {
                id: ahead
                hit: entry.open ? null : entry.hit
                contextId: strip.host.contextId
                hovered: mouse.containsMouse
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: entry.open ? Qt.ArrowCursor : Qt.PointingHandCursor
                onPressed: if (!entry.open) ahead.press()
                onClicked: if (entry.hit && !entry.open) strip.host.stepTo(entry.hit)
            }
            // The whole name, when the row has to cut it.
            Tip {
                text: entry.hit ? entry.hit.title : ""
                shown: (mouse.containsMouse || (entry.open && list.activeFocus)) && title.truncated
                side: "right"
            }

            DiscoverIcon {
                x: 12
                anchors.verticalCenter: parent.verticalCenter
                size: 34
                source: entry.hit ? entry.hit.icon : ""
                name: entry.hit ? entry.hit.title : ""
            }
            Label {
                id: title
                x: 56
                y: 9
                width: parent.width - x - (mark.visible ? 34 : 10)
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
            // Installed, waiting for an update, or on its way.
            Icon {
                id: mark
                visible: entry.state !== ""
                anchors.right: parent.right
                anchors.rightMargin: 10
                y: 11
                size: 14
                name: entry.state === "installed" ? "circle-check" : entry.state === "update" ? "arrow-up" : entry.state === "failed" ? "rotate-ccw" : "clock"
                color: entry.state === "installed" ? Theme.positive : entry.state === "update" ? Theme.accent : entry.state === "failed" ? Theme.danger : Theme.textDim
            }
        }

        // The keyboard is on the open one.
        FocusRing {
            parent: list.currentItem
            ringRadius: Theme.radius
            visible: list.activeFocus && list.currentItem !== null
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
