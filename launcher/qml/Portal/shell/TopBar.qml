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
    // The page that is open is one it can snow on.
    property bool snowHere: false
    // Messages have a lane of their own (see Toasts): the strip between the search button
    // and the activity buttons, which is kept free whether or not a message is showing.
    // The search button gets what is left, and where that is too little it is its icon.
    // Nothing here depends on a message being up, so one arriving moves nothing.
    readonly property real laneMin: 380
    readonly property real room: bar.width - 122 - controls.width - 24
    readonly property real searchWidth: room - 12 - laneMin >= 200 ? Math.min(460, room - 12 - laneMin) : Theme.controlHeight
    readonly property real laneX: 122 + searchWidth + 12
    readonly property real laneWidth: Math.max(0, bar.width - controls.width - 12 - laneX)

    // What the bell has that has not been looked at yet: its dot. The list keeps the rest.
    readonly property int waiting: Notices.unseen

    // The bell's list, from somewhere else: a message about several things opens it.
    function showNotifications() {
        if (!notificationsPopover.showing)
            notificationsPopover.toggle()
    }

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
        // Qt presses a button on Space alone.
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }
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
            width: 84 + (offlineMark.visible ? offlineMark.width + 2 : 0) + (snowButton.visible ? snowButton.width + 2 : 0) + (messagesButton.visible ? messagesButton.width + 2 : 0)
            height: parent.height

            Row {
                anchors.centerIn: parent
                spacing: 2

                // In winter. It keeps its place on the pages without snow, so that nothing beside it moves.
                IconButton {
                    id: snowButton
                    objectName: "snowButton"
                    visible: Winter.possible
                    enabled: bar.snowHere
                    opacity: enabled ? 1 : 0
                    iconName: "snowflake"
                    iconColor: !Settings.snow ? Theme.textDim : hovered || down ? Theme.text : Theme.textMuted
                    tip: Settings.snow ? qsTr("Turn off the snow") : qsTr("Turn on the snow")
                    onClicked: Settings.snow = !Settings.snow

                    Behavior on opacity {
                        NumberAnimation { duration: Theme.fast }
                    }

                    // Struck through while it is off, with a little room on both sides of the line.
                    Item {
                        anchors.centerIn: parent
                        visible: !Settings.snow
                        rotation: 45

                        Rectangle {
                            anchors.centerIn: parent
                            width: 22
                            height: 6
                            color: snowButton.hovered ? Theme.hover : Theme.sunken
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 21
                            height: 1.6
                            radius: 0.8
                            color: snowButton.hovered || snowButton.down ? Theme.text : Theme.textMuted
                            antialiasing: true
                        }
                    }
                }
                // Only while nothing gets through. What it means for the person, and the way to find out why.
                IconButton {
                    id: offlineMark
                    objectName: "offlineMark"
                    readonly property string words: Connection.offline ? qsTr("No internet") : Connection.signInPage ? qsTr("This network wants you to sign in first") : qsTr("The internet isn't responding")
                    visible: Connection.offline || Connection.troubled
                    iconName: "wifi-off"
                    iconColor: Theme.warning
                    tip: qsTr("%1. You can still play what's installed.").arg(words)
                    Accessible.name: words
                    Accessible.description: qsTr("You can still play what's installed. Opens the connection check.")
                    onClicked: {
                        Connection.check()
                        bar.navigate("settings", { section: "network" })
                    }
                }
                // Only once Portal has messages: nothing of them is here before.
                IconButton {
                    id: messagesButton
                    objectName: "messagesButton"
                    visible: Chat.on
                    iconName: "message-circle"
                    active: Chat.shown
                    quiet: true
                    iconColor: Chat.unread > 0 ? Theme.accentText : Chat.shown || hovered ? Theme.text : Theme.textMuted
                    tip: qsTr("Messages")
                    shortcut: "Ctrl M"
                    showTip: !Chat.shown
                    Accessible.description: Chat.unread > 0 ? qsTr("%Ln new", "", Chat.unread) : ""
                    onClicked: Chat.toggle()

                    IconCount {
                        count: Chat.unread
                    }
                }
                IconButton {
                    id: activityButton
                    objectName: "activityButton"
                    iconName: Library.running.length > 0 || Activity.busy > 0 ? "activity" : "download"
                    iconColor: Activity.failed > 0 ? Theme.danger : Activity.busy > 0 ? Theme.accentText : hovered ? Theme.text : Theme.textMuted
                    tip: qsTr("Activity")
                    showTip: !activityPopover.showing
                    Accessible.description: Activity.failed > 0 ? qsTr("%Ln jobs failed", "", Activity.failed)
                                          : Activity.busy > 0 ? qsTr("%Ln jobs running", "", Activity.busy)
                                          : Library.running.length > 0 ? qsTr("A game is running") : qsTr("Nothing running")
                    onClicked: activityPopover.toggle()

                    IconCount {
                        count: Activity.failed > 0 ? Activity.failed : Activity.busy
                        color: Activity.failed > 0 ? Theme.danger : Theme.accentText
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
                    iconColor: bar.waiting > 0 ? Theme.accentText : hovered ? Theme.text : Theme.textMuted
                    tip: qsTr("Notifications")
                    showTip: !notificationsPopover.showing
                    Accessible.description: bar.waiting > 0 ? qsTr("%Ln new", "", bar.waiting) : Notices.count > 0 ? qsTr("%Ln things waiting", "", Notices.count) : qsTr("Nothing waiting")
                    onClicked: notificationsPopover.toggle()

                    IconCount {
                        count: bar.waiting
                    }

                    PopoverSlot {
                        id: notificationsPopover
                        file: "NotificationsPopover.qml"
                        onLoaded: {
                            item.objectName = "notificationsPopover"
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
