import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal

// Which parts of the outfit the stage draws. Drops down from the layers button.
T.Popup {
    id: popup

    property Item owner: null   // the SkinStage whose switches these are

    // Cape and elytra exclude each other, so a click on one has to move the other.
    // A click also cuts a check box loose from its binding; this ties both back.
    function rebind() {
        capeBox.checked = Qt.binding(() => popup.owner ? popup.owner.showCape && !popup.owner.showElytra : false)
        elytraBox.checked = Qt.binding(() => popup.owner ? popup.owner.showElytra : false)
    }

    width: 212
    implicitHeight: body.implicitHeight + 24
    padding: 12
    margins: 8
    focus: true
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutsideParent
    transformOrigin: T.Popup.TopLeft

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
            NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
    }

    background: Item {
        RectangularShadow {
            anchors.fill: panel
            offset.y: 10
            radius: panel.radius
            blur: 32
            color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.22)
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
        Accessible.name: qsTr("Layers")

        Column {
            id: body
            width: parent.width
            spacing: 4

            Label {
                text: qsTr("Outer layer")
                role: "meta"
                color: Theme.textDim
                bottomPadding: 4
            }
            CheckBox {
                objectName: "layerHat"
                width: parent.width
                text: qsTr("Hat")
                checked: popup.owner ? popup.owner.showHat : true
                onToggled: popup.owner.showHat = checked
            }
            CheckBox {
                width: parent.width
                text: qsTr("Jacket")
                checked: popup.owner ? popup.owner.showJacket : true
                onToggled: popup.owner.showJacket = checked
            }
            CheckBox {
                width: parent.width
                text: qsTr("Sleeves")
                checked: popup.owner ? popup.owner.showSleeves : true
                onToggled: popup.owner.showSleeves = checked
            }
            CheckBox {
                width: parent.width
                text: qsTr("Trousers")
                checked: popup.owner ? popup.owner.showPants : true
                onToggled: popup.owner.showPants = checked
            }

            Item {
                width: parent.width
                height: 13

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
            }

            Label {
                text: qsTr("On the back")
                role: "meta"
                color: Theme.textDim
                bottomPadding: 4
            }
            CheckBox {
                id: capeBox
                objectName: "layerCape"
                width: parent.width
                enabled: popup.owner ? popup.owner.hasCape : false
                text: qsTr("Cape")
                checked: popup.owner ? popup.owner.showCape && !popup.owner.showElytra : false
                onToggled: {
                    const on = checked
                    popup.owner.showCape = on
                    if (on)
                        popup.owner.showElytra = false
                    popup.rebind()
                }
            }
            CheckBox {
                id: elytraBox
                objectName: "layerElytra"
                width: parent.width
                text: qsTr("Elytra")
                checked: popup.owner ? popup.owner.showElytra : false
                onToggled: {
                    const on = checked
                    popup.owner.showElytra = on
                    if (on)
                        popup.owner.showCape = true
                    popup.rebind()
                }
            }
            CheckBox {
                objectName: "layerWings"
                width: parent.width
                enabled: popup.owner ? popup.owner.showElytra : false
                text: qsTr("Wings spread")
                checked: popup.owner ? popup.owner.spreadWings : false
                onToggled: popup.owner.spreadWings = checked
            }
            Label {
                visible: popup.owner ? !popup.owner.hasCape : false
                width: parent.width
                text: qsTr("Pick a cape to see it here. An elytra takes its pattern from the cape, and is plain without one.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
                topPadding: 2
            }
        }
    }
}
