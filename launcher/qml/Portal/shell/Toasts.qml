import QtQuick
import QtQuick.Effects
import Portal
import Portal.Backend

// Short-lived messages in the bottom right. Newest at the bottom.
Item {
    id: host

    width: 360
    height: stack.height

    function show(kind, title, detail) {
        toasts.append({ kind: kind, title: title, detail: detail || "" })
        if (toasts.count > 4)
            toasts.remove(0)
    }

    ListModel {
        id: toasts
    }

    Connections {
        target: App
        function onToastRequested(kind, title, detail) {
            host.show(kind, title, detail)
        }
    }

    Column {
        id: stack
        width: parent.width
        spacing: 8

        move: Transition {
            NumberAnimation { properties: "y"; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }

        Repeater {
            model: toasts

            Item {
                id: toast

                required property int index
                required property string kind
                required property string title
                required property string detail

                readonly property color tone: kind === "error" ? Theme.danger : kind === "success" ? Theme.positive : kind === "warning" ? Theme.warning : Theme.accentText

                width: stack.width
                height: body.implicitHeight + 24
                opacity: 0
                Component.onCompleted: {
                    opacity = 1
                    slide.x = 0
                }

                Accessible.role: Accessible.AlertMessage
                Accessible.name: title + (detail.length > 0 ? ". " + detail : "")

                Behavior on opacity {
                    NumberAnimation { duration: Theme.normal }
                }

                transform: Translate {
                    id: slide
                    x: 24
                    Behavior on x {
                        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                    }
                }

                Timer {
                    interval: toast.kind === "error" ? 8000 : 4200
                    running: !toastHover.hovered
                    onTriggered: toasts.remove(toast.index)
                }
                HoverHandler {
                    id: toastHover
                }

                RectangularShadow {
                    anchors.fill: panel
                    offset.y: 10
                    radius: panel.radius
                    blur: 28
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
                Icon {
                    x: 14
                    y: 13
                    name: toast.kind === "error" ? "circle-alert" : toast.kind === "success" ? "circle-check" : toast.kind === "warning" ? "triangle-alert" : "info"
                    size: 17
                    color: toast.tone
                }
                Column {
                    id: body
                    x: 42
                    y: 12
                    width: parent.width - x - 40
                    spacing: 2

                    Label {
                        width: parent.width
                        text: toast.title
                        role: "strong"
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Label {
                        visible: toast.detail.length > 0
                        width: parent.width
                        text: toast.detail
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
                IconButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    y: 6
                    extent: 28
                    iconName: "x"
                    iconSize: 14
                    tip: qsTr("Dismiss")
                    onClicked: toasts.remove(toast.index)
                }
            }
        }
    }
}
