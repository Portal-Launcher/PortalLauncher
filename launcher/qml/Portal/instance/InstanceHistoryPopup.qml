import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../Dates.js" as Dates

// The list of changes made to an instance's content, newest first, each with
// an Undo. Updates are read back from disk; the rest is known until another instance is opened.
T.Popup {
    id: popup

    property var content: null
    // How much each saved working set would change, worked out when the list opens and again when the mods or the sets
    // change under it.
    property var setChanges: []
    signal undoRequested(string changeId)
    signal goBackRequested(var snapshot)

    onAboutToShow: {
        undoList.positionViewAtBeginning()
        countChanges()
    }

    function countChanges() {
        setChanges = content ? content.snapshots.slice(0, 3).map(s => content.snapshotDiff(s).filter(d => d.back).length) : []
    }

    Connections {
        target: popup.content
        enabled: popup.visible
        function onChanged() { popup.countChanges() }
        function onEnabledCountChanged() { popup.countChanges() }
        function onSnapshotsChanged() { popup.countChanges() }
    }

    width: 360
    implicitHeight: body.implicitHeight + 12
    padding: 6
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
    transformOrigin: T.Popup.TopRight

    enter: PopupEnter {}
    exit: PopupExit {}

    background: Item {
        SoftShadow {
            anchors.fill: panel
            offset.y: 10
            radius: panel.radius
            blur: 32
            color: Theme.shadow
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.raised
            border.width: 1
            border.color: Theme.lineStrong
        }
    }

    contentItem: Column {
        id: body

        Accessible.role: Accessible.List
        Accessible.name: qsTr("History")

        Item {
            width: parent.width
            height: 40

            Label {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("History")
                role: "title"
            }
            Label {
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Everything here can be undone")
                role: "small"
                color: Theme.textDim
            }
        }

        // Six in sight; the older ones are further down.
        ListView {
            id: undoList
            objectName: "historyList"
            readonly property bool scrolls: count > 6
            width: parent.width
            height: Math.min(count, 6) * 50
            clip: true
            model: popup.content ? popup.content.history : []
            interactive: scrolls
            boundsBehavior: Flickable.StopAtBounds
            // The arrows go from button to button down the rows, not to the list's own current row.
            keyNavigationEnabled: false

            SmoothWheel {
                flickable: undoList
                enabled: undoList.scrolls
            }
            ScrollBar.vertical: ScrollBar {
                persistent: true
            }

            // Undoing one makes the list anew; it stays where it was scrolled to.
            function undoAt(changeId) {
                const y = contentY
                popup.undoRequested(changeId)
                forceLayout()
                contentY = Math.max(originY, Math.min(y, originY + contentHeight - height))
            }

            delegate: Item {
                id: entry

                required property var modelData
                required property int index

                width: undoList.width - (undoList.scrolls ? 12 : 0)
                height: 50

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusSm
                    // The row lights with its Undo under the keyboard, as under the pointer.
                    color: entryHover.hovered || Pad.within(entry) ? Theme.hover : "transparent"
                }
                HoverHandler {
                    id: entryHover
                }
                Column {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 20 - undo.width - 8
                    spacing: 2

                    Label {
                        width: parent.width
                        text: entry.modelData.title
                        role: "strong"
                    }
                    Label {
                        width: parent.width
                        text: Format.ago(entry.modelData.when) + (entry.modelData.detail.length > 0 ? ", " + entry.modelData.detail : "")
                        role: "small"
                        color: Theme.textDim
                    }
                }
                Button {
                    id: undo
                    objectName: "undo-" + entry.index
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    iconName: "undo-2"
                    text: qsTr("Undo")
                    onActiveFocusChanged: if (activeFocus) undoList.positionViewAtIndex(entry.index, ListView.Contain)
                    onClicked: undoList.undoAt(entry.modelData.changeId)
                }
            }
        }

        // The game's mod set at each clean exit, to go back to when a change turns out wrong.
        Item {
            visible: popup.content !== null && popup.content.snapshots.length > 0
            width: parent.width
            height: visible ? 38 : 0

            Label {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Working versions")
                role: "title"
            }
            Label {
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Saved after each normal exit")
                role: "small"
                color: Theme.textDim
            }
        }

        Repeater {
            model: popup.content ? popup.content.snapshots.slice(0, 3) : []

            Item {
                id: saved

                required property var modelData
                required property int index
                readonly property int changes: popup.setChanges.length > index ? popup.setChanges[index] : 0

                width: body.width
                height: 50

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusSm
                    color: savedHover.hovered || Pad.within(saved) ? Theme.hover : "transparent"
                }
                HoverHandler {
                    id: savedHover
                }
                Column {
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 20 - goBack.width - 8
                    spacing: 2

                    Label {
                        width: parent.width
                        text: Dates.say(saved.modelData.when, "time")
                        role: "strong"
                    }
                    Label {
                        width: parent.width
                        text: saved.modelData.reason
                        role: "small"
                        color: Theme.textDim
                    }
                }
                Button {
                    id: goBack
                    objectName: "goBackSet-" + saved.index
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    iconName: "history"
                    text: saved.changes > 0 ? qsTr("Go back") : qsTr("Same as now")
                    tip: saved.changes > 0 ? qsTr("Changes %Ln things", "", saved.changes) : ""
                    enabled: saved.changes > 0
                    onClicked: {
                        popup.close()
                        popup.goBackRequested(saved.modelData)
                    }
                }
            }
        }

        Label {
            visible: popup.content !== null && popup.content.history.length === 0
            width: parent.width
            leftPadding: 10
            rightPadding: 10
            bottomPadding: 14
            text: qsTr("Nothing to undo. Updates stay listed here, other changes until you open another instance.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
    }
}
