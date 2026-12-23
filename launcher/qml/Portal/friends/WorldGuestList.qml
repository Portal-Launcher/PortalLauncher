import QtQuick
import Portal
import Portal.Backend

// "These friends": who may come into the world being played, picked by hand. Whoever is ticked comes in without asking.
Column {
    id: picker

    // [{ id, name, uuid, chosen }]
    property var people: []
    property string filter: ""
    // Which rows there are, as one text: a tick changes no row, so the list keeps its place and the box its focus.
    readonly property string rows: {
        const needle = filter.trim().toLowerCase()
        return people.filter(p => needle.length === 0 || p.name.toLowerCase().indexOf(needle) >= 0).map(p => p.id).join(",")
    }

    width: parent ? parent.width : 0
    spacing: 8

    SearchField {
        visible: picker.people.length > 8
        width: parent.width
        placeholderText: qsTr("Find a friend")
        onTextChanged: picker.filter = text
    }
    Label {
        visible: picker.rows.length === 0
        width: parent.width
        text: picker.people.length === 0 ? qsTr("Add friends first. Only they can come into your world.") : qsTr("No friend of that name")
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }
    ListView {
        id: list
        objectName: "worldGuestList"
        readonly property int fits: 6
        visible: count > 0
        width: parent.width
        height: Math.min(count, fits) * 36
        clip: true
        model: picker.rows.length > 0 ? picker.rows.split(",") : []
        interactive: count > fits
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Friends who can join this world")

        SmoothWheel {
            flickable: list
            enabled: list.interactive
        }
        ScrollBar.vertical: ScrollBar {
            persistent: true
        }

        delegate: Item {
            id: row
            required property string modelData
            required property int index
            readonly property var person: picker.people.find(p => p.id === modelData) ?? ({ id: modelData, name: "", uuid: "", chosen: false })

            width: list.width - (list.interactive ? 16 : 0)
            height: 36

            FriendAvatar {
                anchors.verticalCenter: parent.verticalCenter
                size: 26
                name: row.person.name
                minecraftUuid: row.person.uuid
                bust: row.person.uuid.length > 0
            }
            CheckBox {
                objectName: "worldGuest-" + row.modelData
                x: 36
                width: parent.width - 36
                anchors.verticalCenter: parent.verticalCenter
                text: row.person.name
                checked: row.person.chosen
                // Reached by keyboard or controller, the row it is on comes into view.
                onActiveFocusChanged: if (activeFocus) list.positionViewAtIndex(row.index, ListView.Contain)
                onClicked: {
                    const on = checked
                    // It shows what is in force, and that comes back from Portal.
                    checked = Qt.binding(() => row.person.chosen)
                    Together.pickForWorld(row.modelData, on)
                }
            }
        }
    }
}
