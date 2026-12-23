import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// The big Play control: the violet piece, cut in two, with a small menu of other ways to launch
// on its arrow. Pressed, the whole of it goes into the page and stays in while the game starts and
// runs: the portal fills its place as the start comes along, and then it is Stop. Same place and
// same width in every state.
Item {
    id: launcher

    property var instance: null
    property var detail: null
    // The page's accent: launch progress fills with it.

    signal settingsRequested()

    readonly property LaunchState launch: LaunchState {
        instance: launcher.instance
    }
    readonly property bool launching: launch.starting
    readonly property bool running: launch.running
    readonly property bool failed: launch.phase === "failed"
    readonly property bool idle: !launching && !running
    // Nothing to start: no instance yet, or one whose version file cannot be read. A game already
    // going can still be stopped.
    readonly property bool playable: instance !== null && (instance.versionKnown || !idle)

    implicitHeight: Theme.controlHeightLg
    // As wide as its words in any language. After a failed start the longer of the two it can show counts,
    // so nothing moves when the pointer comes over it.
    readonly property real wordWidth: failed ? Math.max(wordMetrics.advanceWidth(qsTr("Try again")), wordMetrics.advanceWidth(qsTr("Didn't start")))
                                             : wordMetrics.advanceWidth(launch.word)
    readonly property real runningWidth: Math.max(wordMetrics.advanceWidth(qsTr("Playing")), wordMetrics.advanceWidth(qsTr("Stop")) + 23)
    implicitWidth: launching ? Math.max(250, Math.ceil(wordMetrics.advanceWidth(qsTr("Cancel launch"))) + 96)
                 : running ? Math.max(116, Math.ceil(runningWidth) + 36)
                 : Math.max(launch.blocked ? 204 : 162, Math.ceil(wordWidth) + 27 + 40 + caret.width + 1)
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
        width: parent.width - (launcher.idle ? caret.width + 1 : 0)
        height: parent.height
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        // Qt presses a button on Space alone.
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }
        topPadding: launcher.idle ? body.travel : 2
        bottomPadding: launcher.idle ? Theme.depthLg - topPadding : 1
        // What a press would do shows under the pointer, and with the keyboard on the button.
        readonly property bool hot: hovered || visualFocus

        Accessible.role: Accessible.Button
        Accessible.name: launcher.running ? qsTr("Stop") : launcher.launching ? qsTr("Cancel launch, %1").arg(launcher.launch.stage) : qsTr("Play")
        Accessible.description: launcher.launch.sentence

        onClicked: Library.press(launcher.instance)

        background: Item {
            Groove {
                anchors.fill: parent
                visible: !launcher.idle
                floor: main.hot ? (main.down ? Theme.pressed : Theme.raised) : Theme.groove
                fill: launcher.launching && !main.hot ? launcher.launch.progress : 0
            }
            Block {
                id: body
                anchors.fill: parent
                visible: launcher.idle
                depth: Theme.depthLg
                rightRadius: 0
                down: main.down
                face: launcher.failed ? (main.down ? Theme.pieceDown : main.hovered ? Theme.pieceHover : Theme.piece)
                    : main.down ? Theme.portalDown : main.hovered ? Theme.portalHover : Theme.portal
                lit: launcher.failed ? Theme.pieceLit : Theme.portalLit
                side: launcher.failed ? Theme.pieceSide : Theme.portalSide
            }
            // Before there is anything to measure a short piece runs along the floor of the groove.
            LaunchLine {
                visible: launcher.launching && !launcher.launch.measured
                x: 1
                y: parent.height - 4
                width: parent.width - 2
                height: 3
                instance: launcher.instance
            }
            FocusRing {
                visible: main.visualFocus
                ringRadius: Theme.radiusPiece
            }
        }

        contentItem: Item {
            Row {
                visible: launcher.idle
                anchors.centerIn: parent
                spacing: 9

                readonly property bool said: launcher.failed && !main.hot

                PlayMark {
                    kind: launcher.failed ? (main.hot ? "rotate-ccw" : "triangle-alert") : launcher.launch.blocked ? "log-in" : "play"
                    size: 16
                    color: parent.said ? Theme.danger : launcher.failed ? Theme.text : Theme.portalInk
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    id: idleWord
                    text: launcher.failed ? (main.hot ? qsTr("Try again") : qsTr("Didn't start")) : launcher.launch.word
                    role: "title"
                    color: launcher.failed ? Theme.text : Theme.portalInk
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Row {
                visible: launcher.running
                anchors.centerIn: parent
                spacing: 9

                PlayMark {
                    visible: main.hot
                    kind: "stop"
                    size: 16
                    color: Theme.danger
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: main.hot ? qsTr("Stop") : qsTr("Playing")
                    role: "title"
                    color: main.hot ? Theme.danger : Theme.text
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            LaunchWords {
                visible: launcher.launching && !main.hot
                anchors.fill: parent
                launch: launcher.launch
                filled: launcher.launch.progress > 0 ? width * launcher.launch.progress : 0
            }
            Row {
                visible: launcher.launching && main.hot
                anchors.centerIn: parent
                spacing: 9

                Icon {
                    name: "x"
                    size: 16
                    color: Theme.text
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    text: qsTr("Cancel launch")
                    role: "title"
                    color: Theme.text
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }

        Tip {
            text: launcher.running ? qsTr("Stop the game") : launcher.failed ? launcher.launch.sentence : ""
            shown: main.hot && !main.down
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
        // Qt presses a button on Space alone.
        Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click() }
        Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click() }

        Accessible.role: Accessible.Button
        Accessible.name: qsTr("More ways to play")

        onClicked: launchMenu.popup(caret, caret.width - launchMenu.width, caret.height + 6)

        topPadding: arrowBody.travel
        bottomPadding: Theme.depthLg - topPadding

        background: Item {
            Block {
                id: arrowBody
                anchors.fill: parent
                depth: Theme.depthLg
                leftRadius: 0
                down: caret.down || launchMenu.visible
                face: launcher.failed ? (down ? Theme.pieceDown : caret.hovered ? Theme.pieceHover : Theme.piece)
                    : down ? Theme.portalDown : caret.hovered ? Theme.portalHover : Theme.portal
                lit: launcher.failed ? Theme.pieceLit : Theme.portalLit
                side: launcher.failed ? Theme.pieceSide : Theme.portalSide
            }
            FocusRing {
                visible: caret.visualFocus
                ringRadius: Theme.radiusPiece
            }
        }
        contentItem: Item {
            Icon {
                anchors.centerIn: parent
                name: "chevron-down"
                size: 16
                color: launcher.failed ? Theme.text : Theme.portalInk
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
