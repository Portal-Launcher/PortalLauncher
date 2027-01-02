import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// The big Play control. Shows the launch stage and progress while starting,
// turns into Stop while the game runs, and carries a small menu of other
// ways to launch.
Item {
    id: launcher

    property var instance: null
    property var detail: null
    // The page's accent: launch progress fills with it.
    property color tint: Theme.accent

    signal settingsRequested()

    readonly property LaunchState launch: LaunchState {
        instance: launcher.instance
    }
    readonly property bool launching: launch.starting
    readonly property bool running: launch.running
    readonly property bool closing: running && instance !== null && instance.closing
    readonly property bool failed: launch.phase === "failed"
    readonly property bool idle: !launching && !running
    // With the menu of other ways to play beside it. A game that is set aside can only go on.
    readonly property bool split: idle && !launch.aside
    readonly property color dark: Theme.alpha(Theme.obsidian, 0.88)
    // Nothing to start: no instance yet, or one whose version file cannot be read. A game already
    // going can still be stopped.
    readonly property bool playable: instance !== null && (instance.versionKnown || !idle)

    implicitHeight: Theme.controlHeightLg
    // As wide as its words in any language. After a failed start the longer of the two it can show counts,
    // so nothing moves when the pointer comes over it.
    readonly property real wordWidth: failed ? Math.max(wordMetrics.advanceWidth(qsTr("Try again")), wordMetrics.advanceWidth(qsTr("Didn't start")))
                                             : wordMetrics.advanceWidth(launch.word)
    readonly property real runningWidth: Math.max(wordMetrics.advanceWidth(closing ? qsTr("Closing") : launch.word), wordMetrics.advanceWidth(qsTr("Stop")) + 23)
    implicitWidth: launching ? Math.max(250, Math.ceil(wordMetrics.advanceWidth(qsTr("Cancel launch"))) + 96)
                 : running ? Math.max(116, Math.ceil(runningWidth) + 36)
                 : Math.max(launch.blocked ? 204 : 162, Math.ceil(wordWidth) + 27 + 40 + (split ? caret.width + 1 : 0))
    width: implicitWidth
    enabled: playable
    opacity: playable ? 1 : 0.45

    Behavior on width {
        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    FontMetrics {
        id: wordMetrics
        font: idleWord.font
    }

    T.Button {
        id: main
        objectName: "instancePlay"
        width: parent.width - (launcher.split ? caret.width + 1 : 0)
        height: parent.height
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        // Qt presses a button on Space alone.
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }
        scale: down ? Theme.pressScale : 1
        // What a press would do shows under the pointer, and with the keyboard on the button.
        readonly property bool hot: hovered || visualFocus

        Accessible.role: Accessible.Button
        Accessible.name: launcher.running ? qsTr("Stop") : launcher.launching ? qsTr("Cancel launch, %1").arg(launcher.launch.stage) : launcher.launch.aside ? qsTr("Continue") : qsTr("Play")
        Accessible.description: launcher.launch.sentence

        onClicked: Library.press(launcher.instance)

        Behavior on scale {
            NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
        }

        background: Rectangle {
            topLeftRadius: Theme.radius
            bottomLeftRadius: Theme.radius
            topRightRadius: launcher.split ? 0 : Theme.radius
            bottomRightRadius: launcher.split ? 0 : Theme.radius
            color: {
                if (launcher.running)
                    return main.hot ? Theme.dangerButton : launcher.dark
                if (launcher.launching || (launcher.failed && !main.hot))
                    return launcher.dark
                return main.down ? Theme.buttonPressed : main.hovered ? Theme.buttonHover : Theme.button
            }

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }

            border.width: launcher.failed && !main.hot ? 1 : 0
            border.color: Theme.danger

            // Launch progress fills the button from the left.
            Rectangle {
                visible: launcher.launching
                width: parent.width * launcher.launch.progress
                height: parent.height
                topLeftRadius: Theme.radius
                bottomLeftRadius: Theme.radius
                topRightRadius: width > parent.width - 4 ? Theme.radius : 0
                bottomRightRadius: topRightRadius
                color: Theme.alpha(launcher.tint, 0.5)

                Behavior on width {
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.standard }
                }
            }

            FocusRing {
                visible: main.visualFocus
            }
        }

        contentItem: Item {
            Row {
                visible: launcher.idle
                anchors.centerIn: parent
                spacing: 9

                readonly property bool said: launcher.failed && !main.hot

                Icon {
                    name: launcher.failed ? (main.hot ? "rotate-ccw" : "triangle-alert") : launcher.launch.blocked ? "log-in" : "play"
                    size: launcher.failed ? 16 : 18
                    color: parent.said ? Theme.danger : Theme.buttonInk
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    id: idleWord
                    text: launcher.failed ? (main.hot ? qsTr("Try again") : qsTr("Didn't start")) : launcher.launch.word
                    role: "title"
                    color: parent.said ? Theme.onArt : Theme.buttonInk
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Row {
                visible: launcher.running
                anchors.centerIn: parent
                spacing: 9

                Icon {
                    visible: main.hot
                    name: "stop"
                    size: 14
                    color: Theme.dangerInk
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: main.hot ? qsTr("Stop") : launcher.closing ? qsTr("Closing") : launcher.launch.word
                    role: "title"
                    color: main.hot ? Theme.dangerInk : Theme.onArt
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Item {
                visible: launcher.launching
                anchors.fill: parent

                Icon {
                    id: cancelIcon
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    name: main.hot ? "x" : "loader-circle"
                    size: 16
                    color: Theme.onArt

                    RotationAnimator on rotation {
                        running: launcher.launching && !main.hot && launcher.visible && !Pace.asleep && !Theme.reduceMotion
                        from: 0
                        to: 360
                        duration: Theme.turn
                        loops: Animation.Infinite
                    }
                    onNameChanged: rotation = 0
                }
                Label {
                    anchors.left: cancelIcon.right
                    anchors.leftMargin: 10
                    anchors.right: percent.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    text: main.hot ? qsTr("Cancel launch") : launcher.launch.stage
                    role: "strong"
                    color: Theme.onArt
                }
                Label {
                    id: percent
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: launcher.launch.percent
                    role: "meta"
                    color: Theme.onArtMuted
                }
            }
        }

        Tip {
            text: launcher.closing ? qsTr("The game is saving and closing") : launcher.running ? qsTr("Close or restart the game") : launcher.failed || launcher.launch.aside ? launcher.launch.sentence : ""
            shown: main.hot && !main.down
        }
    }

    T.Button {
        id: caret
        objectName: "instancePlayMenu"
        visible: launcher.split
        anchors.right: parent.right
        width: 37
        height: parent.height
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        // Qt presses a button on Space alone.
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }

        Accessible.role: Accessible.Button
        Accessible.name: qsTr("More ways to play")

        onClicked: launchMenu.popup(caret, caret.width - launchMenu.width, caret.height + 6)

        background: Rectangle {
            topRightRadius: Theme.radius
            bottomRightRadius: Theme.radius
            color: caret.down || launchMenu.visible ? Theme.buttonPressed : caret.hovered ? Theme.buttonHover : Theme.button

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }
            FocusRing {
                visible: caret.visualFocus
            }
        }
        contentItem: Item {
            Icon {
                anchors.centerIn: parent
                name: "chevron-down"
                size: 16
                color: Theme.buttonInk
            }
        }
        Tip {
            text: qsTr("More ways to play")
            shown: (caret.hovered || caret.visualFocus) && !caret.down && !launchMenu.visible
        }

        Menu {
            id: launchMenu
            width: 244

            MenuItem {
                text: qsTr("Play offline")
                iconName: "wifi-off"
                onTriggered: Library.launch(launcher.instance, { offline: true })
            }
            Menu {
                id: accountMenu
                title: qsTr("Play as another account")
                Instantiator {
                    model: Accounts.all
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.name
                        iconName: "user"
                        checkable: true
                        checked: modelData.active
                        onTriggered: Library.launch(launcher.instance, { accountId: modelData.accountId })
                    }
                    onObjectAdded: (index, object) => accountMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => accountMenu.removeItem(object)
                }
            }
            Menu {
                id: serverMenu
                title: qsTr("Join a server on launch")
                // The lists follow the instance a moment after the banner does; until then there is nothing to offer.
                enabled: launcher.detail !== null && launcher.detail.ready.servers && launcher.detail.servers.all.length > 0
                Instantiator {
                    model: launcher.detail && launcher.detail.ready.servers ? launcher.detail.servers.all : []
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.name.length > 34 ? modelData.name.substring(0, 33) + "..." : modelData.name
                        iconName: "server"
                        onTriggered: launcher.detail.servers.join(modelData)
                    }
                    onObjectAdded: (index, object) => serverMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => serverMenu.removeItem(object)
                }
            }
            Menu {
                id: worldMenu
                title: qsTr("Open a world on launch")
                enabled: launcher.detail !== null && launcher.detail.ready.worlds && launcher.detail.worlds.all.length > 0
                Instantiator {
                    model: launcher.detail && launcher.detail.ready.worlds ? launcher.detail.worlds.all : []
                    delegate: MenuItem {
                        required property var modelData
                        text: modelData.name.length > 34 ? modelData.name.substring(0, 33) + "..." : modelData.name
                        iconName: "globe"
                        onTriggered: launcher.detail.worlds.play(modelData)
                    }
                    onObjectAdded: (index, object) => worldMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => worldMenu.removeItem(object)
                }
            }
            MenuSeparator {}
            MenuItem {
                text: qsTr("Launch settings")
                iconName: "sliders-horizontal"
                onTriggered: launcher.settingsRequested()
            }
        }
    }
}
