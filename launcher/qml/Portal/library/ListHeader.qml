import QtQuick
import QtQuick.Templates as T
import Portal
import "LibraryColumns.js" as Columns

// Column titles for the list view. They sit where InstanceRow puts its columns
// (LibraryColumns.js), and the ones that can sort the list are clickable.
Item {
    id: header

    property string sort
    signal sortPicked(string key)

    implicitHeight: 28

    readonly property var at: Columns.at(width)
    readonly property var columns: [
        { label: qsTr("Name"), key: "name", x: 56, width: 120, right: false },
        { label: qsTr("Version"), key: "version", x: at.version, width: at.versionWidth, right: false },
        { label: qsTr("Loader"), key: "", x: at.loader, width: at.loaderWidth, right: false },
        { label: qsTr("Mods"), key: "", x: at.mods, width: at.numberWidth, right: true },
        { label: qsTr("Size"), key: "size", x: at.size, width: at.numberWidth, right: true },
        { label: qsTr("Last played"), key: "lastPlayed", x: at.played, width: at.playedWidth, right: true },
        { label: qsTr("Played"), key: "playtime", x: at.time, width: at.numberWidth, right: true }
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
            visible: modelData.x > 0
            enabled: sortable
            hoverEnabled: true
            focusPolicy: sortable ? Qt.StrongFocus : Qt.NoFocus
            onClicked: header.sortPicked(modelData.key)

            Accessible.role: Accessible.ColumnHeader
            Accessible.name: sortable ? qsTr("Sort by %1").arg(modelData.label) : modelData.label

            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()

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
                        name: column.modelData.key === "name" ? "arrow-down-a-z" : "arrow-down"
                        size: 10
                        color: Theme.text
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
