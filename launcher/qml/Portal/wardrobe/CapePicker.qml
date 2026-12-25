import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format
import "../people/Capes.js" as Capes

// Picks a cape. A few capes sit in a row. An account with many shows the ones
// that fit, the one in use always among them, and a last tile that opens a
// tray with every cape, a search by name and the keyboard.
Item {
    id: picker

    property var capes: []             // { capeId, name, file, worn }, the one on the account first
    property string capeId: ""         // the one picked for the skin on the stage

    signal picked(string capeId)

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
    readonly property alias trayOpen: tray.opened

    function openTray() {
        tray.open()
    }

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
            onClicked: tray.opened ? tray.close() : tray.open()

            background: Rectangle {
                radius: Theme.radius
                color: moreTile.down || tray.opened ? Theme.pressed : moreTile.hovered ? Theme.hover : Theme.raised
                border.width: 1
                border.color: tray.opened ? Theme.lineStrong : Theme.line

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
                shown: moreTile.hovered && !tray.opened
            }
        }
    }

    T.Popup {
        id: tray

        readonly property int columns: Math.max(4, Math.min(8, Math.floor((picker.width + 64 - 28 + picker.gap) / (picker.tile + picker.gap))))
        readonly property var found: {
            const words = filter.text.trim()
            if (words.length === 0)
                return picker.choices
            return picker.choices.filter(c => c.capeId !== "" && Wardrobe.capeMatches(c.name, words))
        }
        readonly property var pointed: {
            const at = grid.hoveredIndex >= 0 ? grid.hoveredIndex : grid.currentIndex
            return at >= 0 && at < found.length ? found[at] : null
        }

        function choose(cape) {
            picker.picked(cape.capeId)
            close()
        }

        x: Math.min(0, picker.width - width)
        y: picker.height + 6
        width: columns * (picker.tile + picker.gap) - picker.gap + 28
        implicitHeight: body.implicitHeight + 28
        padding: 14
        margins: 8
        focus: true
        closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
        transformOrigin: T.Popup.Top

        onOpened: {
            filter.clear()
            grid.currentIndex = Math.max(0, found.findIndex(c => c.capeId === picker.capeId))
            if (filter.visible)
                filter.forceActiveFocus()
            else
                grid.forceActiveFocus()
        }

        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
                NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
        }

        background: Item {
            SoftShadow {
                anchors.fill: panel
                offset.y: 10
                radius: panel.radius
                blur: 32
                color: Theme.shadow
            }
            Rectangle {
                id: panel
                anchors.fill: parent
                radius: Theme.radiusLg
                color: Theme.raised
                border.width: 1
                border.color: Theme.lineStrong
            }
        }

        contentItem: Item {
            implicitHeight: body.implicitHeight

            Accessible.role: Accessible.Dialog
            Accessible.name: qsTr("All capes")

            Column {
                id: body
                width: parent.width
                spacing: 10

                Item {
                    width: parent.width
                    height: Theme.controlHeight

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !filter.visible
                        text: qsTr("%Ln capes", "", picker.capes.length)
                        role: "strong"
                    }
                    SearchField {
                        id: filter
                        objectName: "capeSearch"
                        width: parent.width
                        // A search earns its place once the capes no longer fit in a glance.
                        visible: picker.capes.length > tray.columns * 2
                        placeholderText: qsTr("Find among %1 capes").arg(picker.capes.length)
                        onTextChanged: {
                            grid.hoveredIndex = -1
                            grid.currentIndex = 0
                        }
                        Keys.onDownPressed: grid.forceActiveFocus()
                        Keys.onReturnPressed: {
                            if (tray.found.length > 0)
                                tray.choose(tray.found[Math.max(0, grid.currentIndex)])
                        }
                    }
                }

                GridView {
                    id: grid
                    objectName: "capeGrid"

                    property int hoveredIndex: -1

                    width: parent.width + picker.gap
                    height: Math.min(4, Math.max(1, Math.ceil(count / tray.columns))) * cellHeight - picker.gap
                    visible: count > 0
                    clip: true
                    cellWidth: picker.tile + picker.gap
                    cellHeight: 60 + picker.gap
                    model: tray.found
                    boundsBehavior: Flickable.StopAtBounds
                    keyNavigationEnabled: true
                    activeFocusOnTab: true

                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Capes")

                    SmoothWheel {
                        flickable: grid
                    }
                    ScrollBar.vertical: ScrollBar {}

                    Keys.onReturnPressed: tray.choose(tray.found[currentIndex])
                    Keys.onEnterPressed: tray.choose(tray.found[currentIndex])
                    Keys.onSpacePressed: tray.choose(tray.found[currentIndex])
                    Keys.onUpPressed: event => {
                        if (currentIndex < tray.columns && filter.visible)
                            filter.forceActiveFocus()
                        else
                            event.accepted = false
                    }

                    delegate: CapeSwatch {
                        required property var modelData
                        required property int index

                        objectName: "trayCape-" + (modelData.capeId === "" ? "none" : modelData.capeId)
                        file: modelData.file
                        name: modelData.name
                        about: Capes.about(modelData.texture || "")
                        worn: modelData.worn === true
                        selected: picker.capeId === modelData.capeId
                        current: grid.activeFocus && grid.currentIndex === index
                        showTip: false
                        focusPolicy: Qt.NoFocus
                        onClicked: tray.choose(modelData)
                        onHoveredChanged: {
                            if (hovered)
                                grid.hoveredIndex = index
                            else if (grid.hoveredIndex === index)
                                grid.hoveredIndex = -1
                        }
                    }
                }

                Label {
                    width: parent.width
                    visible: grid.count === 0
                    height: 60
                    verticalAlignment: Text.AlignVCenter
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("No cape is called \"%1\"").arg(filter.text.trim())
                    color: Theme.textMuted
                }

                // The name of the cape under the pointer or the keyboard, so forty swatches are never a guessing game.
                Item {
                    width: parent.width
                    height: 18

                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - (wornTag.visible ? wornTag.width + 8 : 0)
                        text: !tray.pointed ? "" : [tray.pointed.name, Capes.about(tray.pointed.texture || "")].filter(s => s.length > 0).join(". ")
                        role: "small"
                        color: Theme.textMuted
                    }
                    Label {
                        id: wornTag
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        visible: tray.pointed ? tray.pointed.worn === true : false
                        text: qsTr("On your account")
                        role: "meta"
                        color: Theme.textDim
                    }
                }
            }
        }
    }
}
