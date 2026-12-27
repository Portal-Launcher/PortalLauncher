import QtQuick
import Portal
import Portal.Backend

// One instance in the sidebar: a press opens it, the round button at its end plays it.
Item {
    id: pin

    property var instance: null
    property bool pinned: false
    property bool compact: false
    // Its page is open.
    property bool current: false
    // Starting or running: its button stays, to stop it with.
    readonly property bool busy: instance !== null && (instance.launching || instance.running)

    // The button is there for the pointer and for the keyboard, on the row or on the button itself. It is asked of the
    // window, where the keyboard goes from one to the other in one step: the row alone lets go before the button has it.
    readonly property Item focused: pin.Window.activeFocusItem
    readonly property bool keyed: focused !== null && (focused === pin || focused.parent !== null && focused.parent.parent === pin)
    // Also while another window is in front.
    property bool buttonFocused: false
    readonly property bool held: hover.hovered || keyed || buttonFocused || busy

    signal opened()

    implicitHeight: 40
    activeFocusOnTab: true

    Accessible.role: Accessible.Button
    Accessible.name: instance ? instance.name : ""
    Accessible.description: pinned ? qsTranslate("Sidebar", "Pinned instance. Enter opens it.") : ""
    Accessible.onPressAction: opened()

    Keys.onReturnPressed: opened()
    Keys.onEnterPressed: opened()
    Keys.onSpacePressed: opened()

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    TapHandler {
        onTapped: pin.opened()
    }
    FocusRing {
        visible: pin.activeFocus
        ringRadius: Theme.radius
    }

    Rectangle {
        anchors.fill: parent
        radius: Theme.radius
        color: hover.hovered || pin.current ? Theme.raised : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
    }
    Rectangle {
        x: pin.compact ? Math.round((parent.width - width) / 2) : 8
        anchors.verticalCenter: parent.verticalCenter
        width: 26
        height: 26
        radius: 6
        // A hint of the cover behind the icon, so a pinned instance reads like its card.
        color: pin.instance && pin.instance.coverColor.a > 0 ? Theme.mix(Theme.surface, pin.instance.coverColor, 0.3) : Theme.surface

        Image {
            anchors.fill: parent
            anchors.margins: 3
            source: pin.instance ? pin.instance.icon : ""
            sourceSize: Qt.size(48, 48)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
        }
        // The lit line, as under a cover.
        LaunchLine {
            y: parent.height + 1
            width: parent.width
            height: 2
            instance: pin.instance
            stays: true
        }
    }
    Label {
        visible: !pin.compact
        // In line with the names of the pages above.
        x: 42
        width: parent.width - x - (pin.held ? 40 : 8)
        anchors.verticalCenter: parent.verticalCenter
        text: pin.instance ? pin.instance.name : ""
        role: "small"
        font.weight: Font.Medium
        color: hover.hovered || pin.current ? Theme.text : Theme.textMuted
    }
    Loader {
        active: !pin.compact && pin.instance !== null && pin.held
        anchors.right: parent.right
        anchors.rightMargin: 5
        anchors.verticalCenter: parent.verticalCenter
        sourceComponent: PlayButton {
            instance: pin.instance
            extent: 28
            focusPolicy: Qt.TabFocus
            // Qt presses a button on Space alone, and the row would take Enter to open the instance.
            Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
            Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }
            onFocusChanged: pin.buttonFocused = focus
            Component.onDestruction: pin.buttonFocused = false

            FocusRing {
                visible: parent.visualFocus
                ringRadius: parent.width / 2
            }
        }
    }
    Tip {
        text: pin.compact && pin.instance ? pin.instance.name : ""
        shown: hover.hovered && pin.compact
        side: "right"
    }
}
