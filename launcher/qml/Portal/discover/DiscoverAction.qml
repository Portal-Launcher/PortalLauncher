import QtQuick
import Portal
import Portal.Backend

// The right-hand side of a result: the button, or where the install stands,
// with one line underneath that says what else is going to happen.
Item {
    id: action

    property DiscoverCardState card: null
    property bool emphasized: false
    property int buttonWidth: 150
    property bool alignRight: true
    property int captionLines: 2
    // A place that says the same thing in its own words leaves the line out.
    property bool captioned: true
    // Sitting on a picture under a scrim: the words take the picture's ink.
    property bool onArt: false
    // The button's words, when the place it sits in has a better way to say them.
    property string buttonText: card ? card.buttonText : ""
    // A stop of its own for the keyboard and a controller. Off where a list has the keyboard
    // and opens the same things from its own keys (the results, Favorites).
    property bool takesFocus: false

    // Puts the keyboard on the button, or on Cancel while it is under way. False when neither shows.
    function focusButton(reason) {
        if (button.visible) {
            button.forceActiveFocus(reason)
            return true
        }
        if (cancel.item) {
            cancel.item.forceActiveFocus(reason)
            return true
        }
        return false
    }

    // The button turns into progress and back while it has the keyboard: the keyboard
    // follows to what takes its place, or says it has nowhere to go.
    signal keyboardLost()
    function regain() {
        if (!action.takesFocus || !action.visible || !action.enabled)
            return
        if (!focusButton(Qt.TabFocusReason))
            action.keyboardLost()
    }
    readonly property color ink: onArt ? Theme.onArt : Theme.text
    readonly property color inkDim: onArt ? Theme.alpha(Theme.onArt, 0.74) : Theme.textDim

    signal installRequested(Item anchor)
    signal openInstanceRequested(string instanceId)

    readonly property string kind: card ? card.kind : "install"
    readonly property bool hasButton: kind === "install" || kind === "pick" || kind === "update" || kind === "failed" || kind === "blocked"
    readonly property bool busy: kind === "queued" || kind === "working"
    readonly property string captionText: card ? card.caption : ""

    implicitWidth: 196
    implicitHeight: 34 + (caption.visible ? 4 + caption.height : 0)

    Button {
        id: button
        objectName: "discoverAction"
        visible: action.hasButton
        x: action.alignRight ? parent.width - width : 0
        width: Math.min(action.width, Math.max(action.buttonWidth, implicitWidth))
        focusPolicy: action.takesFocus ? Qt.TabFocus : Qt.NoFocus
        onActiveFocusChanged: if (!activeFocus && !visible && action.takesFocus) Qt.callLater(action.regain)
        variant: action.emphasized && action.kind !== "failed" ? "primary" : "secondary"
        iconName: action.kind === "update" ? "arrow-up" : action.kind === "failed" ? "rotate-ccw" : action.kind === "pick" ? "plus" : action.kind === "blocked" ? "external-link" : "download"
        trailingIconName: action.kind === "pick" ? "chevron-down" : ""
        text: action.buttonText
        onClicked: {
            if (action.kind === "failed")
                Discover.retry(action.card.job)
            else
                action.installRequested(button)
        }
    }

    // Installed, incompatible, queued: a plain statement instead of a button.
    Row {
        visible: !action.hasButton && action.kind !== "working"
        x: action.alignRight ? parent.width - width - (cancel.active ? 30 : 0) : 0
        height: 34
        spacing: 7

        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: action.kind === "installed" ? "circle-check" : action.kind === "queued" ? "clock" : "circle-slash"
            size: 15
            color: action.kind === "installed" ? Theme.positive : action.inkDim
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, action.width - 24 - (cancel.active ? 30 : 0))
            text: action.card ? action.card.statusText : ""
            role: "strong"
            color: action.kind === "installed" || action.onArt ? action.ink : Theme.textMuted
        }
    }

    Item {
        visible: action.kind === "working"
        width: parent.width - 30
        height: 34

        Label {
            y: 5
            width: parent.width - percent.width - 8
            text: action.card ? action.card.statusText : ""
            role: "strong"
            color: action.ink
        }
        Label {
            id: percent
            anchors.right: parent.right
            y: 5
            text: qsTr("%1%").arg(Math.round((action.card ? action.card.progress : 0) * 100))
            role: "small"
            tabular: true
            color: action.onArt ? action.inkDim : Theme.textMuted
        }
        ProgressBar {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 3
            width: parent.width
            value: action.card ? action.card.progress : 0
        }
    }

    Loader {
        id: cancel
        active: action.busy
        anchors.right: parent.right
        y: 4
        sourceComponent: IconButton {
            extent: 26
            iconName: "x"
            iconSize: 14
            focusPolicy: action && action.takesFocus ? Qt.TabFocus : Qt.NoFocus
            Component.onDestruction: if (activeFocus && action && action.takesFocus) Qt.callLater(action.regain)
            tip: action && action.kind === "queued" ? qsTr("Remove from queue") : qsTr("Cancel")
            onClicked: if (action && action.card) Discover.cancel(action.card.job)
        }
    }

    Label {
        id: caption
        visible: action.captioned && text.length > 0
        y: 38
        width: parent.width
        horizontalAlignment: action.alignRight ? Text.AlignRight : Text.AlignLeft
        text: action.captionText
        role: "caption"
        font.weight: Font.Normal
        wrapMode: Text.WordWrap
        maximumLineCount: action.captionLines
        color: action.kind === "failed" ? Theme.danger : action.kind === "pick" && action.card && (action.card.ownedCount > 0 || action.card.justAdded) ? Theme.accentText : action.inkDim
    }
}
