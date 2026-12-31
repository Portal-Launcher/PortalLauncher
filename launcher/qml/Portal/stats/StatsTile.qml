import QtQuick
import Portal

// One figure: what it counts, the number with its unit set smaller, and a line under it.
// `big` sets the number in the display face, for the few figures a view leads with.
Item {
    id: tile

    property string iconName: ""
    property color iconTone: Theme.textDim
    property string label
    property string value
    property string unit: ""
    property string detail: ""
    property color detailTone: Theme.textDim
    property string detailIcon: ""
    property bool big: false
    // Set while the figure is not known yet: its place is held.
    property bool waiting: false

    implicitHeight: column.implicitHeight
    implicitWidth: 120

    Accessible.role: pressable ? Accessible.Button : Accessible.StaticText
    // A figure that opens what it stands for.
    property bool pressable: false
    signal pressed()
    activeFocusOnTab: pressable
    Keys.onReturnPressed: event => { event.accepted = pressable; if (pressable) pressed() }
    Keys.onEnterPressed: event => { event.accepted = pressable; if (pressable) pressed() }
    Keys.onSpacePressed: event => { event.accepted = pressable; if (pressable) pressed() }
    Accessible.onPressAction: if (pressable) pressed()
    TapHandler {
        enabled: tile.pressable
        onTapped: tile.pressed()
    }
    HoverHandler {
        id: over
        enabled: tile.pressable
        cursorShape: Qt.PointingHandCursor
    }
    FocusRing {
        visible: tile.activeFocus
        anchors.margins: -10
    }

    // What it says aloud, also read by a group of figures that is one stop (StatsWords.figuresSaid).
    readonly property string spoken: waiting ? label : [label, unit.length > 0 ? value + " " + unit : value, detail].filter(t => t.length > 0).join(", ")
    Accessible.name: spoken

    Column {
        id: column
        width: parent.width
        spacing: tile.big ? 7 : 4

        Row {
            spacing: 6
            width: parent.width

            Icon {
                visible: tile.iconName.length > 0
                name: tile.iconName
                size: 14
                color: tile.iconTone
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                width: Math.min(implicitWidth, parent.width - (tile.iconName.length > 0 ? 20 : 0))
                text: tile.label
                role: "caption"
                color: Theme.textMuted
                elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Item {
            width: parent.width
            height: tile.big ? 40 : 28

            Skeleton {
                visible: tile.waiting
                anchors.verticalCenter: parent.verticalCenter
                width: tile.big ? 96 : 64
                height: tile.big ? 22 : 14
            }
            Row {
                visible: !tile.waiting
                anchors.bottom: parent.bottom
                anchors.bottomMargin: tile.big ? 2 : 3
                spacing: tile.big ? 8 : 4

                Label {
                    id: figure
                    text: tile.value
                    role: tile.big ? "display" : "heading"
                    tabular: true
                }
                Label {
                    visible: tile.unit.length > 0
                    anchors.baseline: figure.baseline
                    text: tile.unit
                    // The lead figures say the whole of it in the display face, as Home does: 24 H 40 MIN.
                    role: tile.big ? "display" : "small"
                    color: tile.big ? Theme.text : Theme.textMuted
                }
            }
        }

        Row {
            visible: tile.detail.length > 0 && !tile.waiting
            width: parent.width
            spacing: 4

            Icon {
                visible: tile.detailIcon.length > 0
                name: tile.detailIcon
                size: 12
                color: tile.detailTone
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                width: parent.width - (tile.detailIcon.length > 0 ? 16 : 0)
                text: tile.detail
                role: "small"
                color: over.hovered && tile.pressable ? Theme.text : tile.detailTone
                elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
}
