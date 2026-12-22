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
    // Messages have a lane of their own (see Toasts): the strip between the search button
    // and the activity buttons, which is kept free whether or not a message is showing.
    // The search button gets what is left, and where that is too little it is its icon.
    // Nothing here depends on a message being up, so one arriving moves nothing.
    readonly property real laneMin: 380
    readonly property real room: bar.width - 122 - controls.width - 24
    readonly property real searchWidth: room - 12 - laneMin >= 200 ? Math.min(460, room - 12 - laneMin) : Theme.controlHeight
    readonly property real laneX: 122 + searchWidth + 12
    readonly property real laneWidth: Math.max(0, bar.width - controls.width - 12 - laneX)

    // A new Portal, instances with a pack update waiting, and what friends are waiting on:
    // the bell's dot and its list come from these. A version kept on purpose is in the list
    // but is not waiting on anybody, so it lights no dot.
    readonly property var pending: Library.updates
    readonly property bool friendsOn: App.pages.indexOf("friends") >= 0 && Friends.signedIn
    // More than three of them are one row in the list (see NotificationsPopover), and count as one.
    readonly property int waiting: (pending.length > 3 ? 1 : pending.length) + (friendsOn ? Friends.requests.length + Friends.invites.filter(v => v.state !== "installing" && v.state !== "installed").length : 0)
                                   + (Together.signedIn ? Together.invites.length : 0) + (PortalUpdate.waiting ? 1 : 0)

    signal navigate(string page, var args)
    // The bell's list came up.
    signal notificationsShown()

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
        width: bar.searchWidth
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
            clip: true

            Icon {
                x: 11
                anchors.verticalCenter: parent.verticalCenter
                name: "search"
                size: 15
                color: Theme.textDim
            }
            Label {
                visible: command.width > 150
                x: 34
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 46
                text: qsTr("Search or jump to anything")
                color: Theme.textDim
            }
        }
    }

    // A launch, from the press on Play to the game window and back, told in the
    // message lane. A message that comes meanwhile sits over it.
    LaunchStrip {
        objectName: "launchStrip"
        x: bar.laneX
        width: bar.laneWidth
        height: Theme.controlHeight
        anchors.verticalCenter: parent.verticalCenter
        onOpenInstance: instance => bar.openInstance(instance)
    }

    Row {
        id: controls
        anchors.right: parent.right
        height: parent.height

        Item {
            width: offlineMark.visible ? 84 + offlineMark.width + 2 : 84
            height: parent.height

            Row {
                anchors.centerIn: parent
                spacing: 2

                // Only while there is no connection. What it means for the person, and the way to find out why.
                IconButton {
                    id: offlineMark
                    objectName: "offlineMark"
                    visible: Connection.offline
                    iconName: "wifi-off"
                    iconColor: Theme.warning
                    tip: qsTr("No internet. What is installed still plays.")
                    Accessible.name: qsTr("No internet connection")
                    Accessible.description: qsTr("What is installed still plays. Opens the connection check.")
                    onClicked: {
                        Connection.check()
                        bar.navigate("settings", { section: "network" })
                    }
                }
                IconButton {
                    id: activityButton
                    objectName: "activityButton"
                    iconName: Library.running.length > 0 || Activity.busy > 0 ? "activity" : "download"
                    tip: qsTr("Activity")
                    showTip: !activityPopover.showing
                    Accessible.description: Activity.failed > 0 ? Format.count(Activity.failed, qsTr("1 job failed"), qsTr("%1 jobs failed"))
                                          : Activity.busy > 0 ? Format.count(Activity.busy, qsTr("1 job running"), qsTr("%1 jobs running"))
                                          : Library.running.length > 0 ? qsTr("A game is running") : qsTr("Nothing running")
                    onClicked: activityPopover.toggle()

                    // Jobs under way: how many, on a small accent badge. Red when one failed.
                    Rectangle {
                        visible: Activity.busy > 0 || Activity.failed > 0
                        x: 17
                        y: 4
                        width: Math.max(14, jobCount.implicitWidth + 6)
                        height: 14
                        radius: 7
                        color: Activity.failed > 0 ? Theme.danger : Theme.accent
                        border.width: 1.5
                        border.color: Theme.sunken

                        Text {
                            id: jobCount
                            anchors.centerIn: parent
                            text: Activity.failed > 0 ? "!" : String(Activity.busy)
                            textFormat: Text.PlainText
                            color: Activity.failed > 0 ? Theme.dangerInk : Theme.accentInk
                            font.pixelSize: 9
                            font.weight: Font.Bold
                        }
                    }
                    // Green means a game is running, here as everywhere else.
                    Rectangle {
                        visible: Library.running.length > 0 && Activity.busy === 0 && Activity.failed === 0
                        x: 21
                        y: 8
                        width: 7
                        height: 7
                        radius: 3.5
                        color: Theme.positive
                        border.width: 1.5
                        border.color: Theme.sunken
                    }

                    PopoverSlot {
                        id: activityPopover
                        file: "ActivityPopover.qml"
                        onLoaded: {
                            item.objectName = "activityPopover"
                            item.openInstance.connect(bar.openInstance)
                            item.navigate.connect(bar.navigate)
                        }
                    }
                }
                IconButton {
                    id: notificationsButton
                    objectName: "notificationsButton"
                    iconName: "bell"
                    tip: qsTr("Notifications")
                    showTip: !notificationsPopover.showing
                    Accessible.description: bar.waiting > 0 ? Format.count(bar.waiting, qsTr("1 thing waiting"), qsTr("%1 things waiting")) : qsTr("Nothing waiting")
                    onClicked: notificationsPopover.toggle()

                    // Only there when something is waiting.
                    Rectangle {
                        visible: bar.waiting > 0
                        x: 20
                        y: 7
                        width: 7
                        height: 7
                        radius: 3.5
                        color: Theme.magenta
                        border.width: 1.5
                        border.color: Theme.sunken
                    }

                    PopoverSlot {
                        id: notificationsPopover
                        file: "NotificationsPopover.qml"
                        onLoaded: {
                            item.objectName = "notificationsPopover"
                            item.updates = Qt.binding(() => bar.pending)
                            item.openInstance.connect(bar.openInstance)
                            item.navigate.connect(bar.navigate)
                            item.aboutToShow.connect(bar.notificationsShown)
                        }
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

                objectName: "chrome" + modelData.act.charAt(0).toUpperCase() + modelData.act.slice(1)
                width: 46
                height: bar.height
                hoverEnabled: true
                focusPolicy: Qt.NoFocus

                Accessible.role: Accessible.Button
                Accessible.name: modelData.tip

                background: Rectangle {
                    color: chrome.modelData.act === "close" ? (chrome.down ? Theme.closeDown : chrome.hovered ? Theme.closeHover : "transparent") : chrome.down ? Theme.pressed : chrome.hovered ? Theme.hover : "transparent"
                }
                contentItem: Item {
                    Icon {
                        anchors.centerIn: parent
                        name: chrome.modelData.icon
                        size: chrome.modelData.act === "max" ? 11 : 15
                        color: chrome.hovered ? (chrome.modelData.act === "close" ? Theme.onArt : Theme.text) : Theme.textMuted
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
