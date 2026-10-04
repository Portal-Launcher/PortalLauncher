import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Short messages, one at a time, docked in the top bar between the search button
// and the activity buttons: the one strip of the window with nothing to press
// under it. They live in the overlay, so a dialog's scrim does not dim them.
// A message can carry one button (App.toastAction); pressing it tells the app
// which message it was.
T.Popup {
    id: host

    // Where the dock is, in window coordinates; the top bar says.
    property real laneX: 0
    property real laneY: 4
    property real laneWidth: 420

    readonly property bool showing: current !== null
    property var current: null
    property var queue: []

    function show(kind, title, detail, actionLabel, actionKey) {
        const message = { kind: kind, title: title, detail: detail || "", actionLabel: actionLabel || "", actionKey: actionKey || "" }
        // Messages wait their turn. A burst keeps the newest few.
        const next = queue.concat([message])
        queue = next.length > 5 ? next.slice(next.length - 5) : next
        if (current === null)
            advance()
    }

    function advance() {
        if (queue.length === 0) {
            current = null
            close()
            return
        }
        current = queue[0]
        queue = queue.slice(1)
        life.restart()
        if (!opened && !visible)
            open()
    }

    function dismiss() {
        advance()
    }

    // The message's button, for a shortcut: the toast itself cannot take keyboard focus.
    function runAction() {
        if (current === null || !hasAction)
            return
        const key = current.actionKey
        dismiss()
        App.toastActionTriggered(key)
    }

    parent: T.Overlay.overlay
    x: laneX
    y: laneY
    z: 1000
    width: Math.max(160, Math.min(440, laneWidth))
    implicitHeight: panelHeight
    padding: 0
    modal: false
    focus: false
    closePolicy: T.Popup.NoAutoClose

    readonly property bool hasAction: current !== null && current.actionLabel.length > 0
    readonly property color tone: current === null ? Theme.info : current.kind === "error" ? Theme.danger : current.kind === "success" ? Theme.positive : current.kind === "warning" ? Theme.warning : Theme.info
    // One line of title and up to two of detail fit under the top bar's own height.
    readonly property real panelHeight: Math.max(44, Math.min(60, body.implicitHeight + 16))

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal }
            NumberAnimation { property: "y"; from: host.laneY - 10; to: host.laneY; duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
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
    }

    // A message with a button stays a little longer, and hovering holds it. When
    // others are waiting a plain one gives way sooner.
    Timer {
        id: life
        interval: {
            const base = host.current === null ? 0 : host.current.kind === "error" ? 8000 : host.hasAction ? 7000 : 4200
            return host.queue.length > 0 && !host.hasAction ? Math.min(base, 2400) : base
        }
        running: host.current !== null && !hold.hovered
        onTriggered: host.advance()
    }

    background: Item {
        RectangularShadow {
            anchors.fill: panel
            offset.y: 8
            radius: panel.radius
            blur: 24
            color: Qt.rgba(0, 0, 0, Theme.dark ? 0.5 : 0.2)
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
        Accessible.name: host.current === null ? "" : host.current.title + (host.current.detail.length > 0 ? ". " + host.current.detail : "")

        Icon {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            name: host.current === null ? "info" : host.current.kind === "error" ? "circle-alert" : host.current.kind === "success" ? "circle-check" : host.current.kind === "warning" ? "triangle-alert" : "info"
            size: 17
            color: host.tone
        }
        Column {
            id: body
            x: 42
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 40 - (host.hasAction ? act.width + 8 : 0)
            spacing: 1

            Label {
                width: parent.width
                text: host.current === null ? "" : host.current.title
                role: "strong"
                elide: Text.ElideRight
            }
            Label {
                visible: host.current !== null && host.current.detail.length > 0
                width: parent.width
                text: host.current === null ? "" : host.current.detail
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
        }
        Button {
            id: act
            objectName: "toastAction"
            visible: host.hasAction
            anchors.right: parent.right
            anchors.rightMargin: 40
            anchors.verticalCenter: parent.verticalCenter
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
