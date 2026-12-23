import QtQuick
import Portal
import Portal.Backend
import "../wardrobe"
import "../people"
import "../people/PeopleWords.js" as PeopleWords
import "../discover"
import "../discover/reviews/ReviewWords.js" as Words

// What friends did lately that they let friends see: a new skin, something they recommend, a line in your guest book.
// It says the day and never the hour. Each leads to the thing itself.
Column {
    id: shelf

    signal navigate(string page, var args)

    readonly property var said: People.lately
    readonly property var items: said.items || []
    property int shown: 5

    function load() {
        if (visible && Friends.source === "portal")
            People.loadLately()
    }
    onVisibleChanged: load()
    // It says that it fills in by itself: asked again while somebody is looking, and at once when the line is back.
    Timer {
        interval: 30000
        repeat: true
        running: shelf.visible && shelf.Window.active && (shelf.said.state === "failed" || shelf.said.state === "offline")
        onTriggered: shelf.load()
    }
    Connections {
        target: Together
        function onAccountChanged() {
            if (Together.online && (shelf.said.state === "failed" || shelf.said.state === "offline"))
                shelf.load()
        }
    }
    Component.onCompleted: load()

    spacing: 10

    Column {
        visible: shelf.items.length === 0 && shelf.said.state === "loading"
        width: parent.width
        spacing: 10
        Repeater {
            model: 3
            Skeleton { required property int index; width: shelf.width; height: 96; radius: Theme.radiusLg; opacity: 1 - index * 0.28 }
        }
    }
    Label {
        visible: shelf.items.length === 0 && shelf.said.state !== "loading"
        width: parent.width
        text: shelf.said.state === "failed" || shelf.said.state === "offline" ? qsTr("Portal can't be reached right now. This fills in by itself when it answers.")
            : qsTr("Nothing new. When a friend wears a new skin or recommends something, it shows up here.")
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.3
    }

    Repeater {
        model: shelf.items.slice(0, shelf.shown)

        Item {
            id: news
            required property var modelData
            required property int index
            readonly property string what: modelData.what
            readonly property var review: what === "review" ? modelData.review : null
            readonly property var hit: review && Reviews.revision >= 0 ? Reviews.projectOf(review) : ({})
            readonly property bool named: what !== "review" || !!hit.title
            readonly property bool lit: over.hovered || activeFocus

            function go() {
                if (what === "skin")
                    shelf.navigate("person", { id: modelData.by.id, name: modelData.by.name, look: modelData.hash })
                else if (what === "review")
                    shelf.navigate("discover", { projectId: hit.id, type: hit.type })
                else
                    shelf.navigate("person", { id: "me", book: true })
            }

            objectName: "lately-" + index
            // A review of something its site does not know any more says nothing.
            visible: named
            width: shelf.width
            height: Math.max(what === "skin" ? 124 : 72, words.height + 28)
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: headline.text
            Accessible.description: body.text
            Accessible.onPressAction: news.go()
            Keys.onReturnPressed: news.go()
            Keys.onEnterPressed: news.go()
            Keys.onSpacePressed: news.go()
            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: news.go() }

            Rectangle {
                anchors.fill: parent
                radius: Theme.radiusLg
                color: news.lit ? Theme.raised : Theme.surface
                border.width: 1
                border.color: Theme.line
                Behavior on color { ColorAnimation { duration: Theme.instant } }
                FocusRing { visible: news.activeFocus; ringRadius: Theme.radiusLg }
            }
            Column {
                id: words
                x: 14
                y: news.what === "skin" ? (news.height - height) / 2 : 14
                width: parent.width - x - 14 - (figures.active ? figures.width + 8 : 0)
                spacing: 10

                Row {
                    width: parent.width
                    spacing: 12
                    PersonFace {
                        id: face
                        size: 40
                        uuid: news.modelData.by.id
                        name: news.modelData.by.name
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: People.open(news.modelData.by.id, news.modelData.by.name) }
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - face.width - 12
                        spacing: 2
                        Label {
                            id: headline
                            width: parent.width
                            text: news.what === "skin" ? qsTr("%1 has a new skin").arg(news.modelData.by.name)
                                : news.what === "review" ? (news.review.answer > 1 ? qsTr("%1 recommends %2") : qsTr("%1 doesn't recommend %2")).arg(news.modelData.by.name).arg(news.hit.title || "")
                                : qsTr("%1 wrote in your guest book").arg(news.modelData.by.name)
                            role: "strong"
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                        }
                        Label {
                            width: parent.width
                            text: PeopleWords.lately(news.modelData.at)
                            role: "small"
                            color: Theme.textDim
                        }
                    }
                }
                Label {
                    id: body
                    visible: text.length > 0
                    width: parent.width
                    text: news.what === "review" ? news.review.words || "" : news.what === "guest" ? news.modelData.words : ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    lineHeight: 1.3
                }
                Row {
                    visible: news.what === "review" && news.named
                    width: parent.width
                    spacing: 10
                    DiscoverIcon {
                        id: projectIcon
                        size: 28
                        source: news.hit.icon || ""
                        name: news.hit.title || ""
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 38 - (get.visible ? get.width + 10 : 0)
                        text: news.review ? Words.time(news.review.minutes, news.review.kind) : ""
                        role: "small"
                        color: Theme.textMuted
                    }
                    // What a friend recommends is one press away, or says that it is here already.
                    Button {
                        id: get
                        objectName: "latelyGet-" + news.index
                        readonly property var have: Discover.revision >= 0 && news.what === "review" && news.named ? Discover.status(news.hit.id, "") : null
                        readonly property bool pack: news.what === "review" && news.review.kind === "modpack"
                        readonly property bool here: have !== null && (pack ? have.state !== "available" && have.state !== "incompatible" : (have.count || 0) > 0)
                        visible: news.what === "review" && news.review.answer > 1 && have !== null
                        anchors.verticalCenter: parent.verticalCenter
                        size: "sm"
                        variant: "secondary"
                        text: here ? (pack ? qsTr("Open") : qsTr("In %Ln instances", "", have.count)) : pack ? qsTr("Get it") : qsTr("Add to instance")
                        onClicked: {
                            if (here && pack)
                                shelf.navigate("instance", { id: have.instanceId })
                            else
                                shelf.navigate("discover", { projectId: news.hit.id, type: news.hit.type, pick: !here })
                        }
                    }
                }
            }
            // The one before, further back, and the new one.
            Loader {
                id: figures
                active: news.what === "skin"
                anchors.right: parent.right
                anchors.rightMargin: 10
                width: 118
                height: parent.height
                sourceComponent: Item {
                    StillFigure {
                        visible: !!news.modelData.was
                        x: 0
                        y: 24
                        width: 52
                        height: 88
                        opacity: 0.4
                        shadow: false
                        yaw: 24
                        file: news.modelData.was && People.revision >= 0 ? People.skin(news.modelData.was.hash) : ""
                        slim: !!news.modelData.was && news.modelData.was.slim === true
                    }
                    StillFigure {
                        x: 48
                        y: 12
                        width: 66
                        height: 104
                        shadow: false
                        yaw: 24
                        turnedYaw: -24
                        turned: news.lit && !Theme.reduceMotion
                        file: People.revision >= 0 ? People.skin(news.modelData.hash) : ""
                        slim: news.modelData.slim === true
                    }
                }
            }
        }
    }
    Button {
        visible: shelf.items.length > shelf.shown
        x: -10
        variant: "ghost"
        text: qsTr("Show more")
        onClicked: shelf.shown += 8
    }
}
