import QtQuick
import Portal
import Portal.Backend

// Instances with a tick each, for choosing which ones take part in sync.
Rectangle {
    id: checklist

    property string filter: ""

    readonly property var words: filter.toLowerCase().split(/\s+/).filter(w => w.length > 0)
    // Only worked out while there is a list to tick. Reading a name, a version and a loader
    // off every instance ties this to three thousand signals at a thousand instances, so with
    // nothing typed the library is taken as it is.
    readonly property bool needed: SettingsSync.enabled && SettingsSync.scope === "chosen"
    readonly property var shown: {
        if (!needed)
            return []
        const all = Library.all
        if (words.length === 0)
            return all
        return all.filter(inst => {
            const hay = (inst.name + " " + inst.mcVersion + " " + inst.loader).toLowerCase()
            for (const word of words) {
                if (hay.indexOf(word) < 0)
                    return false
            }
            return true
        })
    }
    readonly property int rowHeight: 38

    width: parent ? parent.width : 0
    height: 54 + Math.max(rowHeight * 2, Math.min(shown.length, 6) * rowHeight) + 6
    radius: Theme.radius
    color: Theme.window
    border.width: 1
    border.color: Theme.line

    SearchField {
        id: field
        objectName: "syncInstanceFilter"
        x: 10
        y: 10
        width: Math.min(240, parent.width * 0.45)
        placeholderText: qsTr("Find an instance")
        onTextChanged: checklist.filter = text
    }
    Row {
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: field.verticalCenter
        spacing: 16

        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("%1 of %2 take part").arg(SettingsSync.memberCount).arg(Library.count)
            role: "small"
            tabular: true
            color: Theme.textMuted
        }
        SettingsLink {
            text: qsTr("All")
            onClicked: SettingsSync.chosen = Library.all.map(i => i.instanceId)
        }
        SettingsLink {
            text: qsTr("None")
            onClicked: SettingsSync.chosen = []
        }
    }

    ListView {
        id: list
        objectName: "syncInstanceList"
        x: 1
        y: 54
        width: parent.width - 2
        height: parent.height - y - 6
        clip: true
        model: checklist.shown
        reuseItems: true
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        keyNavigationEnabled: true
        highlightMoveDuration: 0
        // Lets the settings page keep the list in view while the keyboard is on it.
        readonly property bool visualFocus: activeFocus

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Instances that take part in sync")

        // Up and Down move through the instances, Space or Enter ticks one.
        function toggleAt(index) {
            const inst = checklist.shown[index]
            if (inst)
                SettingsSync.setMember(inst.instanceId, SettingsSync.chosen.indexOf(inst.instanceId) < 0)
        }
        Keys.onSpacePressed: toggleAt(currentIndex)
        Keys.onReturnPressed: toggleAt(currentIndex)
        Keys.onEnterPressed: toggleAt(currentIndex)

        SmoothWheel {
            flickable: list
        }

        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            id: entry

            required property var modelData

            required property int index

            readonly property bool member: SettingsSync.chosen.indexOf(modelData.instanceId) >= 0
            readonly property bool current: ListView.isCurrentItem && list.activeFocus

            width: list.width
            height: checklist.rowHeight

            Accessible.role: Accessible.CheckBox
            Accessible.name: qsTr("%1, %2 %3").arg(modelData.name).arg(modelData.mcVersion).arg(modelData.loader)
            Accessible.checkable: true
            Accessible.checked: member
            Accessible.onPressAction: {
                list.currentIndex = entry.index
                list.toggleAt(entry.index)
            }
            Accessible.onToggleAction: {
                list.currentIndex = entry.index
                list.toggleAt(entry.index)
            }

            HoverHandler {
                id: entryHover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                gesturePolicy: TapHandler.ReleaseWithinBounds
                onTapped: {
                    list.currentIndex = entry.index
                    SettingsSync.setMember(entry.modelData.instanceId, !entry.member)
                }
            }
            FocusRing {
                visible: entry.current
                anchors.margins: 1
                ringRadius: Theme.radiusSm
                z: 3
            }
            Rectangle {
                anchors.fill: parent
                anchors.leftMargin: 5
                anchors.rightMargin: 5
                anchors.topMargin: 1
                anchors.bottomMargin: 1
                radius: Theme.radiusSm
                color: entryHover.hovered ? Theme.raised : "transparent"
            }
            CheckBox {
                x: 13
                anchors.verticalCenter: parent.verticalCenter
                checked: entry.member
                focusPolicy: Qt.NoFocus
                Accessible.ignored: true
                onClicked: {
                    SettingsSync.setMember(entry.modelData.instanceId, checked)
                    checked = Qt.binding(() => entry.member)
                }
            }
            Rectangle {
                x: 42
                anchors.verticalCenter: parent.verticalCenter
                width: 24
                height: 24
                radius: 6
                color: Theme.sunken

                Image {
                    anchors.fill: parent
                    anchors.margins: 3
                    source: entry.modelData.icon
                    sourceSize: Qt.size(48, 48)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
            }
            Label {
                id: entryName
                x: 76
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width - x - 150)
                text: entry.modelData.name
                color: entry.member ? Theme.text : Theme.textMuted
            }
            Label {
                anchors.left: entryName.right
                anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: entry.modelData.mcVersion + " " + entry.modelData.loader
                role: "meta"
                color: Theme.loaderColor(entry.modelData.loader)
                opacity: entry.member ? 1 : 0.6
            }
            Label {
                visible: !entry.member
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Keeps its own settings")
                role: "small"
                color: Theme.textDim
            }
        }
    }

    Label {
        anchors.centerIn: list
        visible: checklist.shown.length === 0
        text: Library.count === 0 ? qsTr("No instances yet") : qsTr("No instance matches \"%1\"").arg(checklist.filter.trim())
        color: Theme.textDim
    }
}
