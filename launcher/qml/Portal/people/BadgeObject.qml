import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "PeopleWords.js" as PeopleWords

// A badge as a thing. It hangs beside a name and turns a little under the pointer; pressing it brings it close, where it
// can be turned right round. Each turn is a picture out of one strip, so nothing here is drawn live.
T.AbstractButton {
    id: thing

    property string badge
    property real at: 0
    property bool own: false           // it is yours, on your own page
    property int years: 0              // of the badge for years: how many
    property real size: 60
    property color tone: Theme.accent
    readonly property var about: PeopleWords.badge(badge, years)

    width: size
    height: size
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus

    Accessible.role: Accessible.Button
    Accessible.name: about.name
    Accessible.description: about.says
    Accessible.onPressAction: thing.click()
    Keys.onReturnPressed: thing.click()
    Keys.onEnterPressed: thing.click()
    onClicked: held.open()

    contentItem: Item {
        BadgeTurn {
            id: small
            anchors.fill: parent
            badge: thing.badge
            known: thing.about.known
            // From side to side with the pointer, and back to the front when it leaves.
            turn: over.hovered && !Theme.reduceMotion ? (over.point.position.x / thing.width - 0.5) * 0.3 : 0
        }
        HoverHandler { id: over }
    }
    background: Item {
        FocusRing { visible: thing.visualFocus }
    }
    Tip {
        text: thing.about.name
        shown: thing.hovered && !held.opened
    }

    LazyDialog {
        id: held
        dialog: T.Popup {
            id: close
            objectName: "badgeClose"
            parent: T.Overlay.overlay
            x: Math.round((parent.width - width) / 2)
            y: Math.round((parent.height - height) / 2)
            width: 380
            height: Math.min(parent.height - 32, 316 + texts.implicitHeight + 26)
            modal: true
            focus: true
            padding: 0
            closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside
            enter: PopupEnter {}
            exit: DialogExit {}
            readonly property FocusReturn keeper: FocusReturn { popup: close }
            onAboutToShow: {
                keeper.take()
                large.turn = 0
                large.waits = !Theme.reduceMotion && thing.about.known && !large.ready
                if (large.waits)
                    late.restart()
                else if (!Theme.reduceMotion)
                    arrive.restart()
            }
            onClosed: keeper.give()
            T.Overlay.modal: Rectangle { color: Theme.scrim }

            background: Rectangle {
                radius: Theme.radiusXl
                color: Theme.surface
                border.width: 1
                border.color: Theme.lineStrong
            }
            contentItem: Item {
                id: near
                Accessible.role: Accessible.Dialog
                Accessible.name: thing.about.name
                focus: true
                Keys.onLeftPressed: large.turn -= 0.06
                Keys.onRightPressed: large.turn += 0.06
                Keys.onReturnPressed: close.close()
                Keys.onEnterPressed: close.close()

                ProfileGlow {
                    width: parent.width
                    height: 330
                    ends: true
                    keyLight: thing.tone
                    fillLight: thing.tone
                }
                BadgeTurn {
                    id: large
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 34
                    width: 260
                    height: 260
                    fine: close.visible
                    soon: thing.hovered || thing.activeFocus
                    // It comes round once it can be seen well.
                    onReadyChanged: if (ready && close.visible && waits) comes()
                    property bool waits: false
                    function comes() {
                        waits = false
                        arrive.restart()
                    }
                    opacity: waits ? 0 : 1
                    Behavior on opacity { enabled: !large.waits; NumberAnimation { duration: Theme.fast } }
                    badge: thing.badge
                    known: thing.about.known

                    // Not kept waiting for a picture that does not come.
                    Timer {
                        id: late
                        interval: 400
                        onTriggered: if (large.waits) large.comes()
                    }
                    NumberAnimation on turn {
                        id: arrive
                        running: false
                        from: -0.5
                        to: 0
                        duration: 900
                        easing.type: Easing.OutCubic
                    }
                    NumberAnimation on turn {
                        id: coast
                        running: false
                        duration: 900
                        easing.type: Easing.OutCubic
                    }
                    DragHandler {
                        id: drag
                        target: null
                        property real from: 0
                        onActiveChanged: {
                            arrive.stop()
                            coast.stop()
                            if (active) {
                                from = large.turn
                            } else if (!Theme.reduceMotion) {
                                // Let go while it moves, it turns on a little.
                                coast.from = large.turn
                                coast.to = large.turn + Math.max(-1, Math.min(1, centroid.velocity.x / 1400))
                                coast.start()
                            }
                        }
                        onTranslationChanged: if (active) large.turn = from + translation.x / 420
                    }
                    HoverHandler { cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor }
                }
                Column {
                    id: texts
                    x: 32
                    width: parent.width - 64
                    y: 316
                    spacing: 6

                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: thing.about.name
                        role: "display"
                    }
                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        visible: thing.at > 0
                        text: thing.about.since.arg(PeopleWords.month(thing.at))
                        role: "strong"
                    }
                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: thing.about.says
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.25
                    }
                    // Yours says what it is doing for you at this moment.
                    Label {
                        objectName: "badgeTesting"
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        visible: thing.own && thing.badge === "tester" && PortalUpdate.runsEarly
                        text: qsTr("You're testing %1 right now.").arg(PortalUpdate.running)
                        color: Theme.accentText
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Item { width: 1; height: 8 }
                    Button {
                        objectName: "badgeAll"
                        anchors.horizontalCenter: parent.horizontalCenter
                        variant: "ghost"
                        text: qsTr("See every badge")
                        onClicked: {
                            close.close()
                            People.showBadges()
                        }
                    }
                }
            }
        }
    }
}
