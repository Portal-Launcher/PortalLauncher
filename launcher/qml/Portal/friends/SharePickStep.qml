import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Asked when sharing starts from the Friends page: which instance?
Item {
    id: step

    signal picked(var instance)

    readonly property var candidates: {
        const shared = Sharing.packs.map(p => p.instanceId)
        const words = search.text.toLowerCase().split(/\s+/).filter(w => w.length > 0)
        return Library.all.filter(i => {
            if (i.shareRole !== "" || shared.indexOf(i.instanceId) >= 0)
                return false
            const hay = (i.name + " " + i.mcVersion + " " + i.loader).toLowerCase()
            return words.every(w => hay.indexOf(w) >= 0)
        }).sort((a, b) => b.lastPlayed - a.lastPlayed)
    }

    function focusFirst() {
        search.forceActiveFocus()
    }

    SearchField {
        id: search
        objectName: "sharePickSearch"
        width: parent.width
        placeholderText: qsTr("Find an instance")
        Keys.onDownPressed: {
            list.forceActiveFocus()
            list.currentIndex = 0
        }
        onAccepted: {
            if (step.candidates.length > 0)
                step.picked(step.candidates[0])
        }
    }

    ListView {
        id: list
        objectName: "sharePickList"
        anchors.top: search.bottom
        anchors.topMargin: 10
        // A whole number of rows, so the list never rests with one cut off.
        height: Math.max(48 * 3, Math.floor((step.height - y) / 48) * 48)
        width: parent.width
        clip: true
        model: step.candidates
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        currentIndex: -1
        // Arriving with nothing picked yet, the first row shows where the keyboard is.
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0

        SmoothWheel {
            id: wheel
            flickable: list
            step: 96
        }

        ScrollGuard {
            flickable: list
            rowHeight: 48
            wheel: wheel
        }

        ScrollBar.vertical: ScrollBar {
            persistent: true
        }

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Instances you can share")

        Keys.onReturnPressed: {
            if (currentIndex >= 0)
                step.picked(step.candidates[currentIndex])
        }
        Keys.onEnterPressed: {
            if (currentIndex >= 0)
                step.picked(step.candidates[currentIndex])
        }
        Keys.onSpacePressed: {
            if (currentIndex >= 0)
                step.picked(step.candidates[currentIndex])
        }
        Keys.onUpPressed: event => {
            if (currentIndex <= 0)
                search.forceActiveFocus()
            else
                event.accepted = false
        }

        delegate: Item {
            id: row

            required property var modelData
            required property int index
            readonly property bool current: ListView.isCurrentItem && list.activeFocus

            width: list.width
            height: 48

            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.name
            Accessible.description: qsTr("%1, %2").arg(modelData.mcVersion).arg(modelData.loader)
            Accessible.onPressAction: step.picked(row.modelData)

            HoverHandler {
                id: hover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: step.picked(row.modelData)
            }

            Rectangle {
                anchors.fill: parent
                anchors.topMargin: 2
                anchors.bottomMargin: 2
                anchors.rightMargin: 10
                radius: Theme.radius
                color: hover.hovered || row.current ? Theme.raised : "transparent"

                FocusRing {
                    visible: row.current
                }
            }
            Rectangle {
                id: tile
                x: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 32
                height: 32
                radius: 8
                color: Theme.sunken

                Image {
                    anchors.fill: parent
                    anchors.margins: 4
                    source: row.modelData.icon
                    sourceSize: Qt.size(64, 64)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
            }
            Label {
                x: 52
                y: 8
                width: parent.width - x - 110
                text: row.modelData.name
                role: "strong"
            }
            Row {
                x: 52
                y: 27
                spacing: 8

                Label {
                    text: row.modelData.mcVersion
                    role: "meta"
                    color: Theme.textMuted
                }
                Label {
                    text: row.modelData.loader
                    role: "meta"
                    color: Theme.loaderColor(row.modelData.loader)
                }
                Label {
                    visible: row.modelData.modCount > 0
                    text: Format.count(row.modelData.modCount, qsTr("1 mod"), qsTr("%1 mods"))
                    role: "meta"
                    color: Theme.textDim
                }
            }
            Icon {
                visible: hover.hovered || row.current
                anchors.right: parent.right
                anchors.rightMargin: 24
                anchors.verticalCenter: parent.verticalCenter
                name: "arrow-right"
                size: 16
                color: Theme.textMuted
            }
        }
    }

    EmptyState {
        visible: step.candidates.length === 0
        anchors.top: search.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        iconName: Library.count === 0 ? "box" : "search-x"
        quiet: Library.count > 0 && search.text.length > 0
        title: Library.count === 0 ? qsTr("No instances to share") : search.text.length > 0 ? qsTr("Nothing matches \"%1\"").arg(search.text) : qsTr("Everything is already shared")
        detail: Library.count === 0 ? qsTr("Create an instance first, then come back to share it.") : qsTr("Instances you already share are managed from the Shared packs list.")
    }
}
