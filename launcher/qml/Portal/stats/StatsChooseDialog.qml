import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words

// Which instances count in the statistics of all of them. One that is switched off keeps its own statistics, and
// everything played in it goes on being written down.
Dialog {
    id: sheet

    property string filter: ""
    readonly property var all: {
        Stats.revision
        const known = {}
        for (const i of (Stats.play("").instances || []))
            known[i.instanceId] = i.seconds
        return order.map(id => {
            const inst = Library.byId(id)
            return inst ? { id: id, instance: inst, shown: !Stats.hidden(id), seconds: known[id] !== undefined ? known[id] : (Stats.play(id).seconds || 0) } : null
        }).filter(r => r !== null)
    }
    readonly property var shown: {
        const f = filter.trim().toLowerCase()
        return f.length === 0 ? all : all.filter(r => r.instance.name.toLowerCase().includes(f))
    }
    // As it was when the list opened, so no row moves away from under the pointer.
    property var order: []

    function choose() {
        order = Library.all.map(i => ({ id: i.instanceId, name: i.name, seconds: Stats.play(i.instanceId).seconds || 0 }))
                           .sort((a, b) => b.seconds - a.seconds || a.name.localeCompare(b.name)).map(i => i.id)
        filter = ""
        field.text = ""
        open()
        field.forceActiveFocus()
    }

    objectName: "statsChoose"
    title: qsTr("Instances in your statistics")
    subtitle: qsTr("Switch off the ones that shouldn't count, like a copy you only test in. You can switch them back on any time.")
    width: Math.min(540, roomWide - 48)

    Item {
        width: parent.width
        height: Math.min(500, Math.max(240, (sheet.parent ? sheet.parent.height : 800) - 320))

        SearchField {
            id: field
            objectName: "statsChooseFilter"
            width: parent.width
            placeholderText: qsTr("Find an instance")
            onTextChanged: sheet.filter = text
            KeyNavigation.down: rows
        }
        Label {
            visible: sheet.shown.length === 0
            y: field.height + 28
            width: parent.width
            text: qsTr("Nothing matches")
            role: "small"
            color: Theme.textDim
            horizontalAlignment: Text.AlignHCenter
        }
        ListView {
            id: rows
            objectName: "statsChooseRows"
            y: field.height + 10
            width: parent.width
            height: parent.height - y
            clip: true
            model: sheet.shown.length
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: true
            activeFocusOnTab: true
            property bool padArrows: true

            Accessible.role: Accessible.List
            Accessible.name: sheet.title

            SmoothWheel { flickable: rows }
            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row
                required property int index
                readonly property var one: sheet.shown[index] || null
                readonly property bool counts: one !== null && one.shown
                width: rows.width - 12
                height: 58

                function flip() {
                    if (one)
                        Stats.hide(one.id, one.shown)
                }
                Accessible.role: Accessible.CheckBox
                Accessible.name: one ? [one.instance.name, played.text].join(", ") : ""
                Accessible.checked: counts
                Accessible.onToggleAction: flip()
                Accessible.onPressAction: flip()
                Keys.onSpacePressed: flip()
                Keys.onReturnPressed: flip()

                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: Theme.radius
                    color: area.pressed ? Theme.pressed : area.containsMouse ? Theme.hover : "transparent"
                    FocusRing { visible: rows.activeFocus && row.ListView.isCurrentItem }
                }
                InstanceArt {
                    id: art
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: 71
                    height: 40
                    radius: Theme.radiusSm
                    instance: row.one ? row.one.instance : null
                    decodeSize: Qt.size(192, 108)
                    opacity: row.counts ? 1 : 0.45
                }
                Label {
                    x: 91
                    y: 10
                    width: toggle.x - x - 14
                    text: row.one ? row.one.instance.name : ""
                    role: "strong"
                    color: row.counts ? Theme.text : Theme.textMuted
                }
                Label {
                    id: played
                    x: 91
                    y: 30
                    width: toggle.x - x - 14
                    text: !row.one ? "" : row.one.seconds >= 60 ? qsTr("%1 played").arg(Words.span(row.one.seconds)) : qsTr("Not played yet")
                    role: "small"
                    color: Theme.textDim
                }
                Switch {
                    id: toggle
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    quiet: true
                    focusPolicy: Qt.NoFocus
                    checked: row.counts
                    Accessible.ignored: true
                }
                // The whole row is the switch.
                MouseArea {
                    id: area
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        rows.currentIndex = row.index
                        row.flip()
                    }
                }
            }
        }
    }

    actions: [
        Button {
            objectName: "statsChooseAll"
            visible: Stats.hiddenCount > 0
            text: qsTr("Count all of them")
            onClicked: {
                for (const one of sheet.all)
                    Stats.hide(one.id, false)
            }
        },
        Button {
            variant: "primary"
            text: qsTr("Done")
            onClicked: sheet.close()
        }
    ]
}
