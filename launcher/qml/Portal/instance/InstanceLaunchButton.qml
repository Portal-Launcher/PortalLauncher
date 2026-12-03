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

    readonly property bool launching: instance !== null && instance.launching
    readonly property bool running: instance !== null && instance.running
    readonly property bool idle: !launching && !running
    readonly property color dark: Theme.alpha(Theme.obsidian, 0.88)
    // Nothing to start: no instance yet, or one whose version file cannot be read. A game already
    // going can still be stopped.
    readonly property bool playable: instance !== null && (instance.versionKnown || !idle)

    implicitHeight: Theme.controlHeightLg
    implicitWidth: launching ? 250 : running ? 116 : 162
    width: implicitWidth
    enabled: playable
    opacity: playable ? 1 : 0.45

    Behavior on width {
        NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
    }

    T.Button {
        id: main
        objectName: "instancePlay"
        width: parent.width - (launcher.idle ? caret.width + 1 : 0)
        height: parent.height
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        scale: down ? 0.98 : 1

        Accessible.role: Accessible.Button
        Accessible.name: launcher.running ? qsTr("Stop") : launcher.launching ? qsTr("Cancel launch, %1").arg(launcher.instance.stage) : qsTr("Play")

        onClicked: {
            if (!launcher.instance)
                return
            if (launcher.idle)
                Library.launch(launcher.instance)
            else
                Library.stop(launcher.instance)
        }

        Behavior on scale {
            NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
        }

        background: Rectangle {
            topLeftRadius: Theme.radius
            bottomLeftRadius: Theme.radius
            topRightRadius: launcher.idle ? 0 : Theme.radius
            bottomRightRadius: launcher.idle ? 0 : Theme.radius
            color: {
                if (launcher.running)
                    return main.hovered ? Theme.danger : launcher.dark
                if (launcher.launching)
                    return launcher.dark
                return main.down ? Theme.accentPressed : main.hovered ? Theme.accentHover : Theme.accent
            }

            Behavior on color {
                ColorAnimation { duration: Theme.fast }
            }

            // Launch progress fills the button from the left.
            Rectangle {
                visible: launcher.launching
                width: parent.width * (launcher.instance ? launcher.instance.progress : 0)
                height: parent.height
                topLeftRadius: Theme.radius
                bottomLeftRadius: Theme.radius
                topRightRadius: width > parent.width - 4 ? Theme.radius : 0
                bottomRightRadius: topRightRadius
                color: Theme.alpha(launcher.tint, 0.5)

                Behavior on width {
                    NumberAnimation { duration: 120 }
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

                Icon {
                    name: "play"
                    size: 18
                    color: Theme.accentInk
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: qsTr("Play")
                    role: "title"
                    color: Theme.accentInk
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Row {
                visible: launcher.running
                anchors.centerIn: parent
                spacing: 9

                Icon {
                    name: "square"
                    size: 14
                    color: main.hovered ? Theme.dangerInk : Theme.positive
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: qsTr("Stop")
                    role: "title"
                    color: main.hovered ? Theme.dangerInk : Theme.onArt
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
                    name: main.hovered ? "x" : "loader-circle"
                    size: 16
                    color: Theme.onArt

                    RotationAnimator on rotation {
                        running: launcher.launching && !main.hovered && launcher.visible && !Pace.asleep
                        from: 0
                        to: 360
                        duration: 900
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
                    text: main.hovered ? qsTr("Cancel launch") : (launcher.instance ? launcher.instance.stage : "")
                    role: "strong"
                    color: Theme.onArt
                }
                Label {
                    id: percent
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    text: launcher.instance ? Math.round(launcher.instance.progress * 100) + "%" : ""
                    role: "meta"
                    color: Theme.alpha(Theme.onArt, 0.8)
                }
            }
        }

        Tip {
            text: launcher.running ? qsTr("Stop the game") : ""
            shown: main.hovered && !main.down
        }
    }

    T.Button {
        id: caret
        objectName: "instancePlayMenu"
        visible: launcher.idle
        anchors.right: parent.right
        width: 37
        height: parent.height
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus

        Accessible.role: Accessible.Button
        Accessible.name: qsTr("More ways to play")

        onClicked: launchMenu.popup(caret, caret.width - launchMenu.width, caret.height + 6)

        background: Rectangle {
            topRightRadius: Theme.radius
            bottomRightRadius: Theme.radius
            color: caret.down || launchMenu.visible ? Theme.accentPressed : caret.hovered ? Theme.accentHover : Theme.accent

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
                color: Theme.accentInk
            }
        }
        Tip {
            text: qsTr("More ways to play")
            shown: caret.hovered && !caret.down && !launchMenu.visible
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
