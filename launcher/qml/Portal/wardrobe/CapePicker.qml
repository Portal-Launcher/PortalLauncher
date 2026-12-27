import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../people/Capes.js" as Capes

// Picks a cape without leaving the skin. A few capes sit in a row. An account with
// many shows the ones that fit, the one in use always among them, and a last tile
// that leads to all of them on the shelf (CapeShelf).
Item {
    id: picker

    property var capes: []             // { capeId, name, file, worn }, the one on the account first
    property string capeId: ""         // the one picked for the skin on the stage

    signal picked(string capeId)
    signal allRequested()

    readonly property int tile: 42
    readonly property int gap: 8
    readonly property var none: ({ capeId: "", name: qsTr("No cape"), file: "", worn: false })
    // "No cape" first, then the cape in use, then the rest in the order they came.
    readonly property var choices: {
        const out = [none]
        const mine = capes.find(c => c.capeId === capeId)
        if (mine)
            out.push(mine)
        for (const c of capes) {
            if (c.capeId !== capeId)
                out.push(c)
        }
        return out
    }
    readonly property int shown: Wardrobe.capeTilesInRow(width, tile, gap, choices.length)
    readonly property int more: choices.length - shown

    implicitHeight: 60

    Row {
        id: row
        objectName: "capePicker"
        spacing: picker.gap

        Repeater {
            model: picker.choices.slice(0, picker.shown)

            CapeSwatch {
                required property var modelData
                objectName: "cape-" + (modelData.capeId === "" ? "none" : modelData.capeId)
                file: modelData.file
                name: modelData.name
                about: Capes.about(modelData.texture || "")
                worn: modelData.worn === true
                selected: picker.capeId === modelData.capeId
                onClicked: picker.picked(modelData.capeId)
            }
        }

        T.AbstractButton {
            id: moreTile
            objectName: "capeMore"
            visible: picker.more > 0
            implicitWidth: picker.tile
            implicitHeight: 60
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus

            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Show all %1 capes").arg(picker.capes.length)
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
            onClicked: picker.allRequested()

            background: Rectangle {
                radius: Theme.radius
                color: moreTile.down ? Theme.pressed : moreTile.hovered ? Theme.hover : Theme.raised
                border.width: 1
                border.color: Theme.line

                FocusRing {
                    visible: moreTile.visualFocus
                }
            }
            contentItem: Item {
                Column {
                    anchors.centerIn: parent
                    spacing: 3

                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "+" + picker.more
                        role: "strong"
                        tabular: true
                    }
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: qsTr("all")
                        role: "meta"
                        color: Theme.textDim
                    }
                }
            }
            Tip {
                text: qsTr("All %1 capes").arg(picker.capes.length)
                shown: moreTile.hovered
            }
        }
    }
}
