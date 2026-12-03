import QtQuick
import Portal
import Portal.Backend

// A grid of small picture tiles where one is chosen: icons, covers, swatches.
// items: [{ key, url }]; `wide` switches to 16:9 tiles for covers.
Grid {
    id: picker

    property var items: []
    property url current
    property bool wide: false
    property bool pixelated: false
    property int tile: wide ? 96 : 40

    signal picked(url url)

    spacing: 6
    columns: Math.max(1, Math.floor((width + spacing) / (tile + spacing)))

    Repeater {
        model: picker.items

        Item {
            id: cell

            required property var modelData
            // An instance's icon url carries a revision query; the choices do not.
            readonly property bool chosen: String(picker.current).split("?")[0] === String(modelData.url)

            width: picker.tile
            height: picker.wide ? Math.round(picker.tile * 9 / 16) : picker.tile
            activeFocusOnTab: true

            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.key
            Accessible.checked: chosen
            Accessible.onPressAction: picker.picked(cell.modelData.url)

            Keys.onSpacePressed: picker.picked(modelData.url)
            Keys.onReturnPressed: picker.picked(modelData.url)

            HoverHandler {
                id: hover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                onTapped: {
                    cell.forceActiveFocus()
                    picker.picked(cell.modelData.url)
                }
            }

            Rectangle {
                anchors.fill: parent
                radius: Theme.radius
                color: hover.hovered ? Theme.plateHover : Theme.plate
                border.width: cell.chosen ? 2 : 1
                border.color: cell.chosen ? Theme.accent : Theme.line
            }
            Image {
                visible: !picker.wide
                anchors.fill: parent
                anchors.margins: 7
                source: picker.wide ? "" : cell.modelData.url
                sourceSize: Qt.size(64, 64)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
            }
            Cover {
                visible: picker.wide
                anchors.fill: parent
                anchors.margins: 2
                radius: Theme.radius - 2
                source: picker.wide ? cell.modelData.url : ""
                placeholder: Library.coverColorFor(cell.modelData.url).a > 0 ? Library.coverColorFor(cell.modelData.url) : Theme.raised
                pixelated: picker.pixelated
                decodeSize: Qt.size(192, 108)
            }
            FocusRing {
                visible: cell.activeFocus && !cell.chosen
            }
        }
    }
}
