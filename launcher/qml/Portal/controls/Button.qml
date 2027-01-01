import QtQuick
import QtQuick.Templates as T
import Portal

T.Button {
    id: control

    // primary, secondary, ghost, danger, dangerQuiet. dangerQuiet is a destructive action at
    // rest: a secondary button with its words in the danger colour. The solid danger belongs
    // to the last step, inside the confirmation.
    property string variant: "secondary"
    // sm, md, lg
    property string size: "md"
    property string iconName: ""
    property string trailingIconName: ""
    property bool busy: false
    property string tip: ""
    // For choices under each other: icons and words begin on one line.
    property bool fromLeft: false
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

    readonly property bool solid: variant === "primary" || variant === "danger"
    readonly property bool bordered: variant === "secondary" || variant === "dangerQuiet"
    // On a picture a quiet button is a dark see-through plate with white words, in either theme.
    property bool onArt: false
    readonly property color fill: {
        if (onArt && (variant === "secondary" || variant === "ghost"))
            return down ? Theme.artPlateDown : hovered ? Theme.artPlateHover : Theme.artPlate
        if (!enabled)
            return variant === "ghost" ? "transparent" : Theme.raised
        if (variant === "primary")
            return down ? Theme.buttonPressed : hovered ? Theme.buttonHover : Theme.button
        if (variant === "danger")
            return down ? Qt.darker(Theme.dangerButton, 1.2) : hovered ? Qt.darker(Theme.dangerButton, 1.07) : Theme.dangerButton
        if (variant === "ghost")
            return down ? Theme.pressed : hovered ? Theme.hover : "transparent"
        return down ? Theme.pressed : hovered ? Theme.hover : Theme.raised
    }
    // One that stands under every line of a list: its words are as quiet as the line's until it is pointed at.
    property bool quiet: false
    readonly property color ink: !enabled ? Theme.textDisabled : quiet && !hovered && !activeFocus ? Theme.textMuted : variant === "primary" ? Theme.buttonInk : variant === "danger" ? Theme.dangerInk : variant === "dangerQuiet" ? Theme.danger : onArt ? Theme.onArt : Theme.text

    // The icon may say more than the words beside it, such as that it is on.
    property color iconInk: ink

    implicitHeight: size === "lg" ? Theme.controlHeightLg : size === "sm" ? Theme.controlHeightSm : Theme.controlHeight
    // What sits beside the words: the icons and the gaps to them.
    readonly property real besideWords: (iconName.length > 0 ? (size === "lg" ? 18 : size === "sm" ? 14 : 16) + (size === "lg" ? 9 : 7) : 0)
                                        + (trailingIconName.length > 0 ? 14 + (size === "lg" ? 9 : 7) : 0)
    implicitWidth: Math.max(implicitHeight, (text.length > 0 ? words.implicitWidth + besideWords : Math.max(0, besideWords - (size === "lg" ? 9 : 7))) + leftPadding + rightPadding)
    leftPadding: text.length === 0 ? 0 : size === "lg" ? 18 : size === "sm" ? 10 : 13
    rightPadding: leftPadding
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    scale: down ? Theme.pressScale : 1

    Accessible.role: Accessible.Button
    Accessible.name: text.length > 0 ? text : tip

    // Enter presses a button that has the keyboard, as Space does.
    Keys.onReturnPressed: event => {
        if (enabled && !busy && !event.isAutoRepeat)
            click()
        event.accepted = true
    }
    Keys.onEnterPressed: event => {
        if (enabled && !busy && !event.isAutoRepeat)
            click()
        event.accepted = true
    }
    // A busy button is still working on the last press, so it takes no other.
    Keys.onSpacePressed: event => event.accepted = busy

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight

        Row {
            id: row
            anchors.centerIn: control.fromLeft ? undefined : parent
            anchors.verticalCenter: control.fromLeft ? parent.verticalCenter : undefined
            spacing: control.size === "lg" ? 9 : 7
            opacity: control.busy ? 0 : 1

            Icon {
                visible: control.iconName.length > 0
                name: control.iconName
                size: control.size === "lg" ? 18 : control.size === "sm" ? 14 : 16
                color: control.iconInk
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                id: words
                visible: control.text.length > 0
                // Narrower than its words, a button cuts them inside its own edge and says them whole on hover.
                width: Math.min(implicitWidth, Math.max(0, control.availableWidth - control.besideWords))
                text: control.text
                role: control.size === "lg" ? "title" : "strong"
                font.weight: control.solid ? Font.DemiBold : Font.Medium
                color: control.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Icon {
                visible: control.trailingIconName.length > 0
                name: control.trailingIconName
                size: 14
                color: control.ink
                opacity: 0.8
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        // Built while the button is busy and not before: a window has a hundred buttons and
        // hardly ever more than one of them working.
        Loader {
            anchors.centerIn: parent
            active: control.busy
            sourceComponent: Spinner {
                size: 16
                color: control.ink
            }
        }
    }

    background: Rectangle {
        radius: Theme.radius
        color: control.fill
        border.width: control.bordered && control.enabled ? 1 : 0
        border.color: control.onArt ? Theme.onArtLine : Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: control.visualFocus
        }
    }

    MouseArea {
        anchors.fill: parent
        visible: control.busy
        hoverEnabled: false
        Accessible.ignored: true
    }

    Tip {
        text: control.tip.length > 0 ? control.tip : words.truncated ? control.text : ""
        // With a controller there is no pointer to hover: the tip shows for the button it is on.
        shown: (control.hovered || (Pad.active && control.activeFocus)) && !control.down && !control.tipSpent
    }
}
