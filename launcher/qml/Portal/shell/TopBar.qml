import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format

// Strip above the page: history, the command field, and the window buttons.
Item {
    id: bar

    property bool canGoBack: false
    property bool canGoForward: false
    property bool sidebarCompact: false

    // Instances with a pack update waiting; the bell and its list come from this.
    readonly property var pending: Library.all.filter(i => i.updateCount > 0)

    signal back()
    signal forward()
    signal paletteRequested()
    signal sidebarToggled()
    signal openInstance(var instance)

    height: 52

    // Dragging the empty part of the bar moves the window.
    DragHandler {
        target: null
        onActiveChanged: if (active && bar.Window.window) bar.Window.window.startSystemMove()
    }
    TapHandler {
        onDoubleTapped: {
            const w = bar.Window.window
            if (!w)
                return
            if (w.visibility === Window.Maximized)
                w.showNormal()
            else
                w.showMaximized()
        }
    }

    Row {
        x: 4
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        IconButton {
            objectName: "sidebarToggle"
            iconName: bar.sidebarCompact ? "panel-left-open" : "panel-left-close"
            tip: bar.sidebarCompact ? qsTr("Expand sidebar") : qsTr("Collapse sidebar")
            shortcut: "Ctrl B"
            onClicked: bar.sidebarToggled()
        }
        IconButton {
            iconName: "arrow-left"
            tip: qsTr("Back")
            shortcut: "Alt Left"
            enabled: bar.canGoBack
            onClicked: bar.back()
        }
        IconButton {
            iconName: "arrow-right"
            tip: qsTr("Forward")
            shortcut: "Alt Right"
            enabled: bar.canGoForward
            onClicked: bar.forward()
        }
    }

    T.Button {
        id: command
        objectName: "commandField"
        x: 122
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(220, Math.min(460, bar.width - 122 - controls.width - 24))
        height: Theme.controlHeight
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        onClicked: bar.paletteRequested()

        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Search or run a command")

        background: Rectangle {
            radius: Theme.radius
            color: command.hovered ? Theme.hover : Theme.raised
            border.width: 1
            border.color: Theme.line

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }

            FocusRing {
                visible: command.visualFocus
            }
        }
        contentItem: Item {
            Icon {
                x: 11
                anchors.verticalCenter: parent.verticalCenter
                name: "search"
                size: 15
                color: Theme.textDim
            }
            Label {
                x: 34
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 100
                text: qsTr("Search or jump to anything")
                color: Theme.textDim
            }
            Rectangle {
                anchors.right: parent.right
                anchors.rightMargin: 7
                anchors.verticalCenter: parent.verticalCenter
                width: keys.implicitWidth + 12
                height: 20
                radius: 5
                color: Theme.surface
                border.width: 1
                border.color: Theme.line

                Label {
                    id: keys
                    anchors.centerIn: parent
                    text: "Ctrl K"
                    role: "meta"
                    color: Theme.textDim
                }
            }
        }
    }

    Row {
        id: controls
        anchors.right: parent.right
        height: parent.height

        Item {
            width: 84
            height: parent.height

            Row {
                anchors.centerIn: parent
                spacing: 2

                IconButton {
                    id: activityButton
                    objectName: "activityButton"
                    iconName: Library.running.length > 0 ? "activity" : "download"
                    tip: qsTr("Activity")
                    showTip: !activityPopover.visible
                    Accessible.description: Library.running.length > 0 ? qsTr("Something is running") : qsTr("Nothing running")
                    onClicked: activityPopover.opened ? activityPopover.close() : activityPopover.open()

                    // Green means running, here as everywhere else.
                    Rectangle {
                        visible: Library.running.length > 0
                        x: 21
                        y: 8
                        width: 7
                        height: 7
                        radius: 3.5
                        color: Theme.positive
                        border.width: 1.5
                        border.color: Theme.sunken
                    }

                    ActivityPopover {
                        id: activityPopover
                        objectName: "activityPopover"
                        onOpenInstance: instance => bar.openInstance(instance)
                    }
                }
                IconButton {
                    id: notificationsButton
                    objectName: "notificationsButton"
                    iconName: "bell"
                    tip: qsTr("Notifications")
                    showTip: !notificationsPopover.visible
                    Accessible.description: bar.pending.length > 0 ? Format.count(bar.pending.length, qsTr("1 update waiting"), qsTr("%1 updates waiting")) : qsTr("You're all caught up")
                    onClicked: notificationsPopover.opened ? notificationsPopover.close() : notificationsPopover.open()

                    // Only there when something is waiting.
                    Rectangle {
                        visible: bar.pending.length > 0
                        x: 20
                        y: 7
                        width: 7
                        height: 7
                        radius: 3.5
                        color: Theme.magenta
                        border.width: 1.5
                        border.color: Theme.sunken
                    }

                    NotificationsPopover {
                        id: notificationsPopover
                        objectName: "notificationsPopover"
                        updates: bar.pending
                        onOpenInstance: instance => bar.openInstance(instance)
                    }
                }
            }
        }

        Repeater {
            model: App.customChrome ? [
                { icon: "minus", tip: qsTr("Minimize"), act: "min" },
                { icon: "square", tip: qsTr("Maximize"), act: "max" },
                { icon: "x", tip: qsTr("Close"), act: "close" }
            ] : []

            T.Button {
                id: chrome

                required property var modelData

                width: 46
                height: bar.height
                hoverEnabled: true
                focusPolicy: Qt.NoFocus

                Accessible.role: Accessible.Button
                Accessible.name: modelData.tip

                background: Rectangle {
                    color: chrome.modelData.act === "close" ? (chrome.down ? "#b3202e" : chrome.hovered ? "#e5283a" : "transparent") : chrome.down ? Theme.pressed : chrome.hovered ? Theme.hover : "transparent"
                }
                contentItem: Item {
                    Icon {
                        anchors.centerIn: parent
                        name: chrome.modelData.icon
                        size: chrome.modelData.act === "max" ? 11 : 15
                        color: chrome.hovered ? (chrome.modelData.act === "close" ? "#ffffff" : Theme.text) : Theme.textMuted
                    }
                }
                onClicked: {
                    const w = bar.Window.window
                    if (!w)
                        return
                    if (modelData.act === "min")
                        w.showMinimized()
                    else if (modelData.act === "max")
                        w.visibility === Window.Maximized ? w.showNormal() : w.showMaximized()
                    else
                        w.close()
                }
            }
        }
    }
}
