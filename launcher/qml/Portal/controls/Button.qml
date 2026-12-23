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
    // On a picture a quiet button is a piece too: words alone would not read there.
    property bool onArt: false
    // Quiet words have no piece under them: a flat tint under the pointer, on the page alone.
    readonly property bool bare: variant === "ghost" && !onArt
    // Working on the last press, it stays in.
    readonly property bool pushed: down || busy
    readonly property int thickness: bare ? 0 : size === "lg" ? Theme.depthLg : size === "sm" ? Theme.depthSm : Theme.depth
    readonly property color fill: {
        if (bare)
            return !enabled ? "transparent" : down ? Theme.pressed : hovered ? Theme.hover : Theme.alpha(Theme.hover, 0)
        if (!enabled)
            return Theme.pieceOff
        if (variant === "primary")
            return down ? Theme.portalDown : hovered ? Theme.portalHover : Theme.portal
        if (variant === "danger")
            return down ? Qt.darker(Theme.danger, 1.15) : hovered ? Qt.lighter(Theme.danger, 1.08) : Theme.danger
        return pushed ? Theme.pieceDown : hovered ? Theme.pieceHover : Theme.piece
    }
    readonly property color ink: !enabled ? Theme.textDisabled : variant === "primary" ? Theme.portalInk : variant === "danger" ? Theme.dangerInk : variant === "dangerQuiet" ? Theme.danger : Theme.text

    implicitHeight: size === "lg" ? Theme.controlHeightLg : size === "sm" ? Theme.controlHeightSm : Theme.controlHeight
    // What sits beside the words: the icons and the gaps to them.
    readonly property real besideWords: (iconName.length > 0 ? (size === "lg" ? 18 : size === "sm" ? 14 : 16) + (size === "lg" ? 9 : 7) : 0)
                                        + (trailingIconName.length > 0 ? 14 + (size === "lg" ? 9 : 7) : 0)
    implicitWidth: Math.max(implicitHeight, (text.length > 0 ? words.implicitWidth + besideWords : Math.max(0, besideWords - (size === "lg" ? 9 : 7))) + leftPadding + rightPadding)
    leftPadding: text.length === 0 ? 0 : size === "lg" ? 18 : size === "sm" ? 10 : 13
    rightPadding: leftPadding
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    // What is written on the face goes in with it.
    topPadding: bare ? 0 : body.travel
    bottomPadding: enabled ? thickness - topPadding : 0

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

    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight

        Row {
            id: row
            anchors.centerIn: parent
            spacing: control.size === "lg" ? 9 : 7
            opacity: control.busy ? 0 : 1

            PlayMark {
                visible: control.iconName.length > 0
                kind: control.iconName
                size: (control.size === "lg" ? 18 : control.size === "sm" ? 14 : 16) - (kind === "play" ? 2 : 0)
                color: control.ink
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                id: words
                visible: control.text.length > 0
                // Narrower than its words, a button cuts them inside its own edge and says them whole on hover.
                width: Math.min(implicitWidth, Math.max(0, control.availableWidth - control.besideWords))
                text: control.text
                role: control.size === "lg" ? "title" : "strong"
                font.weight: control.solid || control.size === "lg" ? Font.DemiBold : Font.Medium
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

    background: Item {
        Block {
            id: body
            anchors.fill: parent
            face: control.fill
            lit: control.variant === "primary" ? Theme.portalLit : control.variant === "danger" ? Qt.lighter(Theme.danger, 1.3) : Theme.pieceLit
            side: control.variant === "primary" ? Theme.portalSide : control.variant === "danger" ? Qt.darker(Theme.danger, 2.1) : Theme.pieceSide
            depth: control.thickness
            level: control.bare || !control.enabled
            down: control.pushed
        }
        FocusRing {
            visible: control.visualFocus
            ringRadius: Theme.radiusPiece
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
