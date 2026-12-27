import QtQuick
import QtQuick.Templates as T
import Portal

// Square button that is only an icon. Always give it a tip, it doubles as
// the accessible name.
T.Button {
    id: control

    property string iconName
    property string tip: ""
    property string shortcut: ""
    property real iconSize: 16
    property int extent: Theme.controlHeight
    property bool active: false
    // Marks the on-state with a step of value instead of the accent.
    property bool quiet: false
    // Off while something the button opened is covering the place the tip would go.
    property bool showTip: true
    property color iconColor: onImage ? (active ? Theme.buttonInk : Theme.onArt) : active ? (quiet ? Theme.text : Theme.accentText) : hovered || down ? Theme.text : Theme.textMuted
    property bool onImage: false
    // A press puts the tip away: what it opened (a menu, an editor) belongs where the tip
    // would come back. It is back once the pointer has left the button and come back to it,
    // unless a menu or popover that came up after the press is still open.
    property bool tipSpent: false
    property bool tipLeft: false
    property var tipBefore: []

    // What is up over the page (menus, popovers, dialogs), leaving out the tip itself.
    function overlayShown() {
        const overlay = T.Overlay.overlay
        const tipItem = TipHost.popup.contentItem ? TipHost.popup.contentItem.parent : null
        const out = []
        if (!overlay)
            return out
        for (let i = 0; i < overlay.children.length; i++) {
            const c = overlay.children[i]
            if (c.visible && c !== tipItem)
                out.push(c)
        }
        return out
    }
    function tipPress() {
        if (!hovered)
            return
        tipSpent = true
        tipLeft = false
        tipBefore = overlayShown()
    }
    onPressed: tipPress()
    // Enter and Space press through click(); a press seen already is not taken again.
    onClicked: if (!tipSpent) tipPress()
    onHoveredChanged: {
        if (!hovered) {
            tipLeft = true
        } else if (tipSpent && tipLeft && !overlayShown().some(c => tipBefore.indexOf(c) < 0)) {
            tipSpent = false
            tipBefore = []
        }
    }

    implicitWidth: extent
    implicitHeight: extent
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    scale: down ? Theme.pressScaleSmall : 1

    Accessible.role: Accessible.Button
    Accessible.name: tip

    // Enter presses a button that has the keyboard, as Space does.
    Keys.onReturnPressed: event => {
        if (enabled && !event.isAutoRepeat)
            click()
        event.accepted = true
    }
    Keys.onEnterPressed: event => {
        if (enabled && !event.isAutoRepeat)
            click()
        event.accepted = true
    }

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            name: control.iconName
            size: control.iconSize
            color: control.enabled ? control.iconColor : Theme.textDisabled

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }
        }
    }

    background: Rectangle {
        radius: Theme.radius
        color: {
            // What is on stands on the picture in the colour of a button.
            if (control.onImage && control.active)
                return control.down ? Theme.buttonPressed : control.hovered ? Theme.buttonHover : Theme.button
            if (control.onImage)
                return control.down ? Theme.artPlateDown : control.hovered ? Theme.artPlateHover : Theme.artPlate
            if (control.active)
                return control.quiet ? Theme.pressed : Theme.accentWash
            return control.down ? Theme.pressed : control.hovered ? Theme.hover : "transparent"
        }

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: control.visualFocus
        }
    }

    Tip {
        text: control.tip
        shortcut: control.shortcut
        // With a controller there is no pointer to hover: the tip shows for the button it is on.
        shown: (control.hovered || (Pad.active && control.activeFocus)) && !control.down && !control.tipSpent && control.showTip
    }
}
