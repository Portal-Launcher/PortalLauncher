import QtQuick
import QtQuick.Templates as T
import Portal

// Column titles for the list view. They line up with InstanceRow's columns
// and the ones that can sort the list are clickable.
Item {
    id: header

    property string sort
    signal sortPicked(string key)

    implicitHeight: 28

    readonly property var columns: [
        { label: qsTr("Name"), key: "name", x: 56, width: 120, right: false, minWidth: 0 },
        { label: qsTr("Version"), key: "version", x: width - 520, width: 70, right: false, minWidth: 760 },
        { label: qsTr("Loader"), key: "", x: width - 440, width: 80, right: false, minWidth: 680 },
        { label: qsTr("Mods"), key: "", x: width - 350, width: 70, right: true, minWidth: 900 },
        { label: qsTr("Last played"), key: "lastPlayed", x: width - 262, width: 110, right: true, minWidth: 600 },
        { label: qsTr("Played"), key: "playtime", x: width - 140, width: 60, right: true, minWidth: 0 }
    ]

    Repeater {
        model: header.columns

        T.AbstractButton {
            id: column

            required property var modelData
            readonly property bool sortable: modelData.key !== ""
            readonly property bool current: sortable && header.sort === modelData.key

            x: modelData.x
            width: modelData.width
            height: header.height
            visible: header.width > modelData.minWidth
            enabled: sortable
            hoverEnabled: true
            focusPolicy: sortable ? Qt.StrongFocus : Qt.NoFocus
            onClicked: header.sortPicked(modelData.key)

            Accessible.role: Accessible.ColumnHeader
            Accessible.name: sortable ? qsTr("Sort by %1").arg(modelData.label) : modelData.label

            contentItem: Item {
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.right: column.modelData.right ? parent.right : undefined
                    spacing: 4
                    layoutDirection: column.modelData.right ? Qt.RightToLeft : Qt.LeftToRight

                    Label {
                        text: column.modelData.label
                        role: "meta"
                        color: column.current ? Theme.text : column.hovered ? Theme.textMuted : Theme.textDim
                    }
                    Icon {
                        visible: column.current
                        name: "arrow-down"
                        size: 10
                        color: Theme.accentText
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
            background: Item {
                FocusRing {
                    visible: column.visualFocus
                    ringRadius: Theme.radiusSm
                }
            }
        }
    }
}
