import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Short messages, one at a time, in a lane of their own: the strip of the top bar
// between the search button and the activity buttons, which the bar keeps free for
// them. A message is never wider than that lane, so it cannot sit on a control;
// one that needs a second line grows downward, over the top edge of the page.
// When more are waiting it says how many. They live in the overlay, so a
// dialog's scrim does not dim them.
// A message can carry one button (App.toastAction); pressing it tells the app
// which message it was.
T.Popup {
    id: host

    // Where the lane is, in window coordinates; the top bar says.
    property real laneX: 0
    property real laneY: 4
    property real laneWidth: 420
    property real laneHeight: 44
    // A game is in front of the window: nobody is reading, so a message stays until somebody can.
    property bool asleep: false
    // The window is the one in front. Only a message that has to be read waits for it.
    property bool attended: true

    readonly property bool showing: current !== null
    property var current: null
    property var queue: []

    function show(kind, title, detail, actionLabel, actionKey) {
        const message = { kind: kind, title: title, detail: detail || "", actionLabel: actionLabel || "", actionKey: actionKey || "", times: 1 }
        // The same again is said once, with how often: ten mods that failed alike are one message.
        if (current !== null && same(current, message)) {
            current = again(current)
            life.restart()
            return
        }
        const known = queue.findIndex(m => same(m, message))
        if (known >= 0) {
            queue = queue.map((m, i) => i === known ? again(m) : m)
            return
        }
        // Messages wait their turn. In a burst the oldest that only says something went well makes room; one that
        // went wrong, or has a button, is never lost unseen.
        const next = queue.concat([message])
        if (next.length > 5) {
            const spare = next.findIndex(m => m.actionLabel.length === 0 && (m.kind === "success" || m.kind === "info"))
            if (spare >= 0)
                next.splice(spare, 1).forEach(host.left)
        }
        queue = next
        if (current === null)
            advance()
    }

    // It cannot be pressed any more. What waited for that goes ahead now, and not by a clock of its own.
    function left(message) {
        if (message !== null && message.actionKey.length > 0)
            App.toastLeft(message.actionKey)
    }

    function same(a, b) {
        return a.kind === b.kind && a.title === b.title && a.detail === b.detail && a.actionLabel === b.actionLabel && a.actionKey === b.actionKey
    }
    function again(message) {
        return Object.assign({}, message, { times: message.times + 1 })
    }

    readonly property string heading: current === null ? "" : current.times > 1 ? qsTr("%1 (%2 times)").arg(current.title).arg(current.times) : current.title

    function advance() {
        left(current)
        if (queue.length === 0) {
            current = null
            close()
            return
        }
        current = queue[0]
        queue = queue.slice(1)
        life.restart()
        // Also while the one before it is still fading out: visible then, and about to be gone.
        if (!opened)
            open()
    }

    function dismiss() {
        advance()
    }

    // Takes back the messages whose button key starts with `prefix`, shown or waiting: what
    // they say is seen somewhere else now, or is no longer true.
    function withdraw(prefix) {
        const taken = queue.filter(m => m.actionKey.startsWith(prefix))
        queue = queue.filter(m => !m.actionKey.startsWith(prefix))
        taken.forEach(host.left)
        if (current !== null && current.actionKey.startsWith(prefix))
            advance()
    }

    // Portal's own update says "ready" or "out" once. Once that has moved on (restarted, fetched,
    // asked to wait for the game), the message would offer a press that no longer fits.
    Connections {
        target: PortalUpdate
        // Shown or still waiting in the queue: either way it would offer what no longer fits.
        function onChanged() {
            if (PortalUpdate.state !== "ready" || PortalUpdate.restartArmed || PortalUpdate.handedOver)
                host.withdraw("portal.update.restart")
            if (PortalUpdate.state !== "out")
                host.withdraw("portal.update.get")
        }
    }

    // The message's button, for a shortcut: the toast itself cannot take keyboard focus.
    function runAction() {
        if (current === null || !hasAction)
            return
        const pressed = current
        // Pressed before it leaves, so that leaving does not count as letting it go by.
        App.toastActionTriggered(pressed.actionKey)
        // What it did may have taken the message back already; the one shown now has not been read.
        if (current === pressed)
            dismiss()
    }

    parent: T.Overlay.overlay
    x: laneX
    y: laneY
    z: 1000
    width: Math.min(680, laneWidth)
    implicitHeight: Math.max(laneHeight, body.implicitHeight + 16)
    padding: 0
    modal: false
    focus: false
    closePolicy: T.Popup.NoAutoClose

    readonly property bool hasAction: current !== null && current.actionLabel.length > 0
    // What "Help make Portal better" sends counts as said once this has been up: all of it is on screen, for long enough,
    // while the window is in front.
    readonly property bool whole: current !== null && current.actionKey.startsWith("together.help.")
    readonly property color tone: current === null ? Theme.info : current.kind === "error" ? Theme.danger : current.kind === "success" ? Theme.positive : current.kind === "warning" ? Theme.warning : Theme.info
    // There is room for two lines of title, or a title and two lines of detail. What
    // is still cut short is read in full by hovering the message, which also holds it.
    readonly property bool clipped: detailLabel.truncated || titleLabel.truncated

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
            NumberAnimation { property: "y"; from: host.laneY - Theme.rise; to: host.laneY; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.fast }
    }

    Connections {
        target: App
        function onToastRequested(kind, title, detail) {
            host.show(kind, title, detail)
        }
        function onToastActionRequested(kind, title, detail, actionLabel, actionKey) {
            host.show(kind, title, detail, actionLabel, actionKey)
        }
        function onToastsWithdrawn(prefix) {
            host.withdraw(prefix)
        }
    }

    // A message with a button stays a little longer, and hovering holds it. When
    // others are waiting a plain one gives way sooner.
    Timer {
        id: life
        interval: {
            const base = host.current === null ? 0 : host.whole ? 16000 : host.current.kind === "error" ? 8000 : host.hasAction ? 7000 : 4200
            return host.queue.length > 0 && !host.hasAction ? Math.min(base, 2400) : base
        }
        running: host.current !== null && !hold.hovered && !host.asleep && (!host.whole || host.attended)
        onTriggered: host.advance()
    }

    background: Item {
        SoftShadow {
            anchors.fill: panel
            offset.y: 8
            radius: panel.radius
            blur: 24
            color: Theme.shadowLow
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
        HoverHandler {
            id: hold
        }

        Accessible.role: Accessible.AlertMessage
        Accessible.name: host.current === null ? "" : host.heading + (host.current.detail.length > 0 ? ". " + host.current.detail : "")

        Icon {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            name: host.current === null ? "info" : host.current.kind === "error" ? "circle-alert" : host.current.kind === "success" ? "check" : host.current.kind === "warning" ? "triangle-alert" : "info"
            size: 17
            color: host.tone
        }
        Column {
            id: body
            x: 42
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 40 - (host.hasAction && !host.whole ? act.width + 8 : 0) - (waiting.visible ? waiting.width + 10 : 0)
            spacing: 1

            Label {
                id: titleLabel
                // Hovering the message says it in full already.
                property bool tipWhenCut: false
                width: parent.width
                text: host.heading
                role: "strong"
                wrapMode: Text.WordWrap
                maximumLineCount: host.whole ? 4 : detailLabel.visible ? 1 : 2
                elide: Text.ElideRight
            }
            Label {
                id: detailLabel
                property bool tipWhenCut: false
                visible: host.current !== null && host.current.detail.length > 0
                width: parent.width
                text: host.current === null ? "" : host.current.detail
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                maximumLineCount: host.whole ? 12 : 2
                elide: Text.ElideRight
            }
            // Room for the button, which stands under words that are said in full: beside them it made a narrow column.
            Item {
                visible: host.whole
                width: 1
                height: act.height + 8
            }
        }
        // How many more are waiting behind this one.
        Label {
            id: waiting
            objectName: "toastWaiting"
            visible: host.queue.length > 0
            anchors.right: act.visible && !host.whole ? act.left : parent.right
            anchors.rightMargin: act.visible && !host.whole ? 10 : 40
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("+%1").arg(host.queue.length)
            role: "meta"
            color: Theme.textDim
            Accessible.name: qsTr("%1 more messages waiting").arg(host.queue.length)
        }
        Tip {
            text: host.current === null ? "" : detailLabel.truncated ? host.current.detail : host.heading
            shown: hold.hovered && host.clipped && !act.hovered
        }
        Button {
            id: act
            objectName: "toastAction"
            visible: host.hasAction
            x: host.whole ? body.x : parent.width - width - 40
            y: host.whole ? body.y + body.height - height : Math.round((parent.height - height) / 2)
            size: "sm"
            text: host.current === null ? "" : host.current.actionLabel
            onClicked: host.runAction()
        }
        IconButton {
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            extent: 28
            iconName: "x"
            iconSize: 14
            tip: qsTr("Dismiss")
            onClicked: host.dismiss()
        }
    }
}
