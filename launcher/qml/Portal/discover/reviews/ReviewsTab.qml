import QtQuick
import Portal
import Portal.Backend
import "../"
import "ReviewWords.js" as Words

// The reviews tab of a project: what everybody together thinks, the player's own answer, then what others wrote, the
// people they know first.
Item {
    id: tab

    required property Item host
    property var hit: null
    property var versions: []
    property int gutter: 28

    readonly property var page: Reviews.page
    readonly property string state_: page.state || "off"
    readonly property var rows: page.reviews || []
    readonly property int answer: page.answer || 0
    readonly property bool narrowed: answer > 0 || (page.tag || "") !== ""
    readonly property var mine: page.mine && page.mine.id !== undefined ? page.mine : hit && Reviews.revision >= 0 ? Reviews.mine(hit) : ({})
    readonly property real span: Math.min(width - gutter * 2, 860)
    property var reported: null
    property string reportedWhat: "words"
    property var answered: null

    function load() {
        if (hit)
            Reviews.open(hit)
    }
    readonly property string about: hit ? hit.id + "/" + (hit.alsoId || "") : ""
    onAboutChanged: load()
    Component.onCompleted: load()
    Component.onDestruction: Reviews.close()

    Connections {
        target: Reviews
        enabled: tab.visible
        function onRefused(code, message) { App.toast("error", qsTr("That did not work"), message) }
        function onReported() { App.toast("success", qsTr("Thanks. Portal staff will check it"), "") }
    }
    Connections {
        target: Reviews
        // Also when the form is open already and scrolled away.
        function onEditAsked(key) {
            if (tab.hit && key === tab.hit.id)
                Qt.callLater(list.positionViewAtBeginning)
        }
    }

    ListView {
        id: list
        objectName: "reviewList"
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        spacing: 12
        // One card is a few labels; a little ahead keeps the wheel smooth.
        cacheBuffer: 600
        reuseItems: false
        // More of them are added below the ones being read. A bare count would make every card anew, back at the top.
        model: cards
        bottomMargin: 40

        readonly property int wanted: tab.state_ === "ready" ? tab.rows.length : 0
        // Another project, or another of the answers, starts at the top.
        readonly property string whose: (tab.page.key || "") + "|" + tab.answer
        onWhoseChanged: startOver()
        onWantedChanged: fill()
        Component.onCompleted: fill()

        function fill() {
            if (cards.count > wanted)
                cards.remove(wanted, cards.count - wanted)
            while (cards.count < wanted)
                cards.append({ at: cards.count })
        }
        function startOver() {
            cards.clear()
            fill()
            positionViewAtBeginning()
        }

        ListModel {
            id: cards
        }

        ScrollBar.vertical: ScrollBar {}
        SmoothWheel {
            flickable: list
        }
        onAtYEndChanged: if (atYEnd && tab.page.more === true) Reviews.more()

        header: Item {
            width: list.width
            height: head.height + 16
            // It grows upwards, over the first review: who was at its top stays there.
            property real was: 0
            onHeightChanged: {
                if (list.contentY <= -was + 2)
                    Qt.callLater(list.positionViewAtBeginning)
                was = height
            }

            Column {
                id: head
                x: tab.gutter
                y: 4
                width: tab.span
                spacing: 18

                ReviewSummary {
                    width: parent.width
                    hit: tab.hit
                    page: tab.page
                    onTagPicked: tag => Reviews.showTag(tag)
                }
                ReviewWrite {
                    visible: Reviews.available
                    width: parent.width
                    height: visible ? implicitHeight : 0
                    hit: tab.hit
                    mine: tab.mine
                    // From the top, with their answer first.
                    onEditingChanged: if (editing) Qt.callLater(list.positionViewAtBeginning)
                }
                Segmented {
                    objectName: "reviewFilter"
                    visible: Reviews.available && (tab.rows.length > 1 || tab.narrowed)
                    value: tab.answer
                    options: [{ value: 0, label: qsTr("All") }, { value: 3, label: Words.answer(3).label }, { value: 1, label: Words.answer(1).label }]
                    onPicked: v => {
                        Reviews.show(v)
                        value = Qt.binding(() => tab.answer)
                    }
                }
                Column {
                    visible: tab.state_ === "loading"
                    width: parent.width
                    spacing: 12
                    Repeater {
                        model: tab.state_ === "loading" ? 3 : 0
                        Skeleton { width: tab.span; height: 118; radius: Theme.radiusLg }
                    }
                }
                Item {
                    visible: note.title !== ""
                    width: parent.width
                    height: visible ? note.implicitHeight + 40 : 0

                    EmptyState {
                        id: note
                        anchors.centerIn: parent
                        width: parent.width
                        quiet: tab.state_ === "ready"
                        iconName: tab.state_ === "off" ? "message-square" : "wifi-off"
                        title: tab.state_ === "off" ? qsTr("Reviews need a Portal account")
                            : tab.state_ === "offline" || tab.state_ === "failed" ? qsTr("Can't load the reviews")
                            : tab.state_ === "ready" && tab.rows.length === 0 ? (tab.narrowed ? qsTr("No reviews with this answer") : qsTr("No reviews to read yet")) : ""
                        detail: tab.state_ === "off" ? qsTr("Sign in with your Minecraft account to read reviews and rate what you have played.")
                            : tab.state_ === "offline" || tab.state_ === "failed" ? tab.page.message || ""
                            : tab.narrowed ? "" : qsTr("Be the first to write one.")

                        Button {
                            visible: tab.state_ === "off"
                            variant: "primary"
                            text: qsTr("Go to Friends to sign in")
                            onClicked: tab.host.navigate("friends", {})
                        }
                        Button {
                            visible: tab.state_ === "offline" || tab.state_ === "failed"
                            iconName: "refresh-cw"
                            text: qsTr("Try again")
                            onClicked: Reviews.retry()
                        }
                    }
                }
            }
        }

        delegate: Item {
            required property int index
            readonly property var one: tab.rows[index] || ({})
            width: list.width
            height: shown.implicitHeight

            // On screen, all of it or as much as fits, for a second: it was there to be read.
            Timer {
                readonly property real top: parent.y - list.contentY
                interval: 1000
                running: tab.visible && Qt.application.state === Qt.ApplicationActive && !shown.own && top > -40 && (top + parent.height < list.height + 40 || top < list.height * 0.3)
                onTriggered: Reviews.saw(parent.one)
            }
            ReviewCard {
                id: shown
                x: tab.gutter
                width: tab.span
                height: implicitHeight
                review: parent.one
                type: tab.hit ? tab.hit.type : "mod"
                versions: tab.versions
                maker: (tab.page.makes || []).includes(parent.one.project) && parent.one.audience === undefined
                onReportRequested: what => {
                    tab.reported = review
                    tab.reportedWhat = what
                    dialogs.active = true
                    dialogs.item.report.open()
                }
                onAnswerRequested: {
                    tab.answered = review
                    dialogs.active = true
                    dialogs.item.begin(review.reply ? review.reply.words : "")
                }
            }
        }
        footer: Item {
            width: list.width
            height: tab.page.loadingMore === true ? 60 : 0
            Spinner {
                visible: parent.height > 0
                anchors.centerIn: parent
            }
        }
    }
    Loader {
        id: dialogs
        active: false
        sourceComponent: ReviewDialogs {
            review: tab.reported
            what: tab.reportedWhat
            answered: tab.answered
        }
    }
}
