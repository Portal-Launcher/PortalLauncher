import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Skins this PC already has that the account may have worn before Portal kept
// a history. Nothing here can say which account wore what, so the person picks;
// only the ones an account brought into Portal's own folder come ticked.
Dialog {
    id: dialog
    objectName: "historyFill"

    readonly property var history: Wardrobe.history
    property var picked: ({})
    property bool ticked: false        // the likely ones were ticked for this look
    readonly property var fresh: history ? history.candidates.filter(c => !c.inHistory) : []
    readonly property int pickedCount: Object.keys(picked).length
    readonly property string who: history && history.accountName.length > 0 ? history.accountName : qsTr("this account")

    function look() {
        picked = ({})
        ticked = false
        Wardrobe.scanForHistory()
        open()
    }

    function tickLikely() {
        if (ticked || !history || history.scanning)
            return
        ticked = true
        const next = {}
        for (const c of history.candidates) {
            if (c.likely)
                next[c.key] = true
        }
        picked = next
    }

    width: Math.min(560, parent.width - 48)
    title: qsTr("Skins on this PC that %1 may have worn").arg(who)
    subtitle: !history ? ""
              : history.scanning ? qsTr("Reading Portal's skins folder and the launchers on this PC. Nothing is changed and nothing is sent.")
              : history.candidates.length === 0 ? qsTr("Nothing to add. Portal looked in its own skins folder, the Minecraft Launcher, Prism Launcher and its relatives, and ATLauncher.")
              : fresh.length === 0 ? qsTr("Every skin found here is in the history already.")
              : qsTr("Pick the ones %1 wore. A launcher does not say which account wore a skin or when, so these go in without a date.").arg(who)

    onClosed: {
        if (history)
            history.dropCandidates()
    }

    Connections {
        target: dialog.history
        function onCandidatesChanged() {
            dialog.tickLikely()
        }
    }

    Spinner {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: dialog.history !== null && dialog.history.scanning
        running: visible
        size: 22
    }

    ListView {
        id: list
        objectName: "historyFillList"
        width: parent.width
        height: Math.min(contentHeight, 340)
        visible: dialog.history !== null && !dialog.history.scanning && dialog.history.candidates.length > 0
        clip: true
        model: dialog.history ? dialog.history.candidates : []
        spacing: 4
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        // The rows take the keyboard themselves; the arrows go from row to row, not to the list.
        keyNavigationEnabled: false

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {}

        delegate: Rectangle {
            id: row

            required property var modelData
            readonly property bool on: dialog.picked[modelData.key] === true

            objectName: "candidate-" + modelData.name
            width: list.width - 10
            height: 68
            radius: Theme.radius
            color: on ? Theme.accentWash : rowHover.hovered && !modelData.inHistory ? Theme.raised : "transparent"
            border.width: 1
            border.color: on ? Theme.accentLine : Theme.line
            opacity: modelData.inHistory ? 0.55 : 1
            // A row is a tick box: Enter or Space ticks it, as a click does. One already in the history is not.
            activeFocusOnTab: !modelData.inHistory

            Accessible.role: Accessible.CheckBox
            Accessible.name: modelData.name
            Accessible.description: modelData.where
            Accessible.checked: on
            Accessible.onPressAction: row.toggle()
            Accessible.onToggleAction: row.toggle()

            Keys.onPressed: event => {
                if (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter && event.key !== Qt.Key_Space)
                    return
                if (!event.isAutoRepeat)
                    row.toggle()
                event.accepted = true
            }

            // Inside the row: the list clips what would stand outside it.
            FocusRing {
                visible: row.activeFocus
                anchors.margins: 1
                ringRadius: Theme.radius - 4
            }

            function toggle() {
                if (modelData.inHistory)
                    return
                const next = Object.assign({}, dialog.picked)
                if (next[modelData.key])
                    delete next[modelData.key]
                else
                    next[modelData.key] = true
                dialog.picked = next
            }

            HoverHandler {
                id: rowHover
                cursorShape: row.modelData.inHistory ? Qt.ArrowCursor : Qt.PointingHandCursor
            }
            TapHandler {
                onTapped: row.toggle()
            }

            StillFigure {
                x: 8
                y: 4
                width: 42
                height: 60
                file: row.modelData.file
                slim: row.modelData.slim
                shadow: false
            }
            Column {
                x: 62
                width: parent.width - 62 - 46
                anchors.verticalCenter: parent.verticalCenter
                spacing: 3

                Label {
                    width: parent.width
                    text: row.modelData.name
                    role: "strong"
                    elide: Text.ElideRight
                }
                Label {
                    width: parent.width
                    text: row.modelData.inHistory ? qsTr("In the history already") : row.modelData.where
                    role: "small"
                    color: Theme.textMuted
                    elide: Text.ElideRight
                }
                Label {
                    width: parent.width
                    visible: row.modelData.likely
                    // Why this one came ticked.
                    text: qsTr("Saved to Portal's skins folder by an account")
                    role: "small"
                    color: Theme.accentText
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                visible: !row.modelData.inHistory
                width: 20
                height: 20
                radius: 6
                color: row.on ? Theme.accent : "transparent"
                border.width: row.on ? 0 : 1
                border.color: Theme.lineStrong

                Icon {
                    anchors.centerIn: parent
                    visible: row.on
                    name: "check"
                    size: 13
                    color: Theme.accentInk
                }
            }
        }
    }

    Label {
        width: parent.width
        visible: dialog.history !== null && !dialog.history.scanning && dialog.history.unreadable > 0
        text: Format.count(dialog.history ? dialog.history.unreadable : 0,
                           qsTr("1 file in the skins folder is not a skin Minecraft can use and was left out."),
                           qsTr("%1 files in the skins folder are not skins Minecraft can use and were left out."))
        role: "small"
        color: Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    actions: [
        Button {
            text: qsTr("Close")
            onClicked: dialog.close()
        },
        Button {
            objectName: "historyFillAll"
            visible: dialog.fresh.length > 1 && dialog.pickedCount < dialog.fresh.length
            text: qsTr("Pick all %1").arg(dialog.fresh.length)
            onClicked: {
                const next = {}
                for (const c of dialog.fresh)
                    next[c.key] = true
                dialog.picked = next
            }
        },
        Button {
            objectName: "historyFillConfirm"
            variant: "primary"
            enabled: dialog.pickedCount > 0
            text: dialog.pickedCount > 0 ? Format.count(dialog.pickedCount, qsTr("Add 1 to the history"), qsTr("Add %1 to the history")) : qsTr("Add")
            onClicked: {
                const added = dialog.history.addCandidates(Object.keys(dialog.picked))
                dialog.close()
                if (added > 0)
                    App.toast("success", Format.count(added, qsTr("Added 1 skin to the history"), qsTr("Added %1 skins to the history")),
                              qsTr("They are under Before Portal kept a history."))
            }
        }
    ]
}
