import QtQuick
import Portal
import Portal.Backend
import "Social.js" as Social
import "../Dates.js" as Dates
import "../people"
import "../people/Compare.js" as Compare
import "../people/PeopleWords.js" as PeopleWords
import "../discover/reviews/ReviewWords.js" as Words

// Under the picture: what you and the friend who is picked have together, what they did lately, and the packs you
// both play. Only what is known, and only what they let friends see.
Column {
    id: between

    property var person: null
    property var player: null
    property bool portal: false

    signal navigate(string page, var args)
    signal bellRequested(bool on)

    readonly property string userId: person ? person.userId : ""
    readonly property string name: !person ? "" : person.nick || person.name
    readonly property bool wide: width >= 620
    readonly property var facts: portal && userId.length > 0 && People.revision >= 0 ? People.person(userId).profile || ({}) : ({})
    readonly property var mutual: facts.friends || []
    readonly property var met: player && player.met.length > 0 ? player.met[0] : null
    readonly property double since: person && person.friendSince > 0 ? person.friendSince : 0
    readonly property var packs: person ? Sharing.packs.filter(p => p.ownerId === userId || p.members.some(m => m.userId === userId)) : []
    // Asked for only while they show how much they play: the packs both have, with the hours of each.
    readonly property var versus: portal && userId.length > 0 && People.revision >= 0 && People.compares.length >= 0 && People.comparing(userId) === "on" ? People.comparison(userId) : ({})
    readonly property var both: versus.me && versus.them ? Compare.packsOfBoth(versus.me, versus.them) : []
    function hoursIn(side, key) {
        const pack = side ? (side.packs || []).find(p => p.key === key) : null
        return pack && pack.seconds > 0 ? pack.seconds : 0
    }

    // Everybody's news instead of only theirs.
    property bool everybody: false
    onUserIdChanged: everybody = false
    readonly property var news: (People.lately.items || []).filter(n => n.by && n.by.id === userId && (n.what !== "review" || (Reviews.revision >= 0 && !!Reviews.projectOf(n.review).title)))

    // For scripted runs.
    function probe() {
        return { userId: userId, mutual: mutual.length, met: met !== null, since: since, packs: packs.length, both: both.length, news: news.length, comparing: portal ? People.comparing(userId) : "" }
    }

    spacing: 0

    component Fact: Item {
        id: fact

        property string iconName: ""
        property var instance: null
        property string title: ""
        property string detail: ""
        property bool opens: false
        default property alias more: extra.data
        signal opened()

        width: parent ? parent.width : 0
        height: 58
        activeFocusOnTab: opens
        Accessible.role: opens ? Accessible.Button : Accessible.StaticText
        Accessible.name: title
        Accessible.description: detail
        Accessible.onPressAction: if (opens) opened()
        Keys.onReturnPressed: if (opens) opened()
        Keys.onEnterPressed: if (opens) opened()
        Keys.onSpacePressed: if (opens) opened()

        HoverHandler {
            id: over
            enabled: fact.opens
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            enabled: fact.opens
            onTapped: fact.opened()
        }
        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: -10
            radius: Theme.radius
            color: over.hovered ? Theme.raised : "transparent"
            FocusRing {
                anchors.margins: 0
                visible: fact.activeFocus
            }
        }
        InstanceArt {
            visible: fact.instance !== null
            width: 62
            height: 38
            anchors.verticalCenter: parent.verticalCenter
            radius: Theme.radiusSm
            decodeSize: Qt.size(192, 108)
            instance: fact.instance
        }
        Icon {
            visible: fact.instance === null
            x: between.packs.length > 0 ? 22 : 1
            anchors.verticalCenter: parent.verticalCenter
            name: fact.iconName
            size: 18
            color: Theme.accentText
        }
        Column {
            // Under each other, with or without a pack's picture among them.
            x: between.packs.length > 0 ? 74 : 36
            width: extra.x - x - 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Label {
                width: parent.width
                text: fact.title
                role: "strong"
                font.pixelSize: 14
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
                maximumLineCount: fact.detail.length > 0 ? 1 : 2
            }
            Label {
                visible: text.length > 0
                width: parent.width
                text: fact.detail
                color: Theme.textMuted
            }
        }
        Row {
            id: extra
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    Grid {
        width: parent.width
        columns: between.wide ? 2 : 1
        columnSpacing: 28
        rowSpacing: 26

        Column {
            id: us
            objectName: "youAndThem"
            width: between.wide ? Math.floor((between.width - 28) / 2) : between.width
            spacing: 0

            SectionHeading {
                width: parent.width
                height: 36
                title: qsTr("You and %1").arg(between.name)
            }
            Repeater {
                model: between.packs.slice(0, 2)

                Fact {
                    id: sharedPack
                    required property var modelData
                    readonly property var mine: Library.revision >= 0 ? Library.byId(modelData.instanceId) : null
                    instance: mine
                    iconName: "package"
                    title: modelData.name
                    detail: modelData.updateAvailable ? qsTr("Shared pack, update ready")
                          : modelData.changeCount > 0 && modelData.changesKnown ? qsTr("Shared pack, %Ln changes", "", modelData.changeCount) : qsTr("Shared pack")
                    opens: mine !== null
                    onOpened: between.navigate("instance", { id: modelData.instanceId })
                }
            }
            Fact {
                visible: between.met !== null
                iconName: "clock"
                title: between.met ? qsTr("Last played together %1").arg(PeopleWords.dayAgo(between.met.last)) : ""
                detail: between.met && between.met.instance ? between.met.instance : ""
            }
            Fact {
                visible: between.since > 0 || between.mutual.length > 0
                iconName: "users"
                readonly property string known: between.mutual.length === 0 ? "" : between.mutual.length === 1 ? qsTr("%1 knows them too").arg(between.mutual[0].name)
                                              : qsTr("%1 know them too", "several people, as in \"Juniper and Novaa\"").arg(Social.peopleLine(between.mutual.map(f => f.name)))
                title: between.since > 0 ? qsTr("Friends since %1").arg(Dates.say(between.since, new Date(between.since).getFullYear() === new Date().getFullYear() ? "month" : "monthYear")) : known
                detail: between.since > 0 ? known : ""
            }
            Fact {
                id: bellFact
                visible: between.portal && between.person !== null && !between.person.gone && (between.person.world || "").length === 0 && between.packs.length < 2
                iconName: "bell"
                title: qsTr("Tell me when I can join their world")

                Switch {
                    objectName: "bellSwitch"
                    checked: between.person !== null && between.person.bell === true
                    Accessible.name: bellFact.title
                    onToggled: between.bellRequested(checked)
                }
            }
            Label {
                visible: !between.portal && between.packs.length === 0 && between.met === null && between.since <= 0
                width: parent.width
                topPadding: 8
                text: qsTr("Share a pack with them, and it shows up here.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
        }

        Column {
            objectName: "theirNews"
            visible: between.portal && Friends.social
            width: us.width
            spacing: 0

            SectionHeading {
                width: parent.width
                height: 36
                title: qsTr("Recent activity")

                Button {
                    objectName: "newsOfAll"
                    visible: Friends.count > 1
                    variant: "ghost"
                    text: between.everybody ? qsTr("Only %1").arg(Social.clip(between.name, 16)) : qsTr("All friends")
                    onClicked: between.everybody = !between.everybody
                }
            }
            Label {
                visible: !between.everybody && between.news.length === 0
                width: parent.width
                topPadding: 8
                text: People.lately.state === "failed" || People.lately.state === "offline" ? qsTr("Portal can't be reached right now. This loads when it's back.")
                    : People.lately.state === "loading" ? "" : qsTr("Nothing new.")
                color: Theme.textMuted
                wrapMode: Text.WordWrap
            }
            Repeater {
                model: between.everybody ? [] : between.news.slice(0, 3)

                Item {
                    id: one
                    required property var modelData
                    required property int index
                    readonly property var hit: modelData.what === "review" && Reviews.revision >= 0 ? Reviews.projectOf(modelData.review) : ({})
                    function go() {
                        if (modelData.what === "skin")
                            between.navigate("person", { id: modelData.by.id, name: modelData.by.name, look: modelData.hash })
                        else if (modelData.what === "review")
                            between.navigate("discover", { projectId: hit.id, type: hit.type })
                        else
                            between.navigate("person", { id: "me", book: true })
                    }

                    objectName: "news-" + index
                    width: parent.width
                    height: said.height + 18
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: what.text
                    Accessible.description: words.text
                    Accessible.onPressAction: one.go()
                    Keys.onReturnPressed: one.go()
                    Keys.onEnterPressed: one.go()
                    Keys.onSpacePressed: one.go()
                    HoverHandler {
                        id: overOne
                        cursorShape: Qt.PointingHandCursor
                    }
                    TapHandler {
                        onTapped: one.go()
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.leftMargin: -10
                        radius: Theme.radius
                        color: overOne.hovered ? Theme.raised : "transparent"
                        FocusRing {
                            anchors.margins: 0
                            visible: one.activeFocus
                        }
                    }
                    FriendAvatar {
                        y: 9
                        size: 32
                        name: between.name
                        minecraftUuid: between.person ? between.person.minecraftUuid || "" : ""
                        bust: true
                    }
                    Column {
                        id: said
                        x: 44
                        y: 9
                        width: parent.width - x - 8
                        spacing: 2

                        Label {
                            id: what
                            width: parent.width
                            text: one.modelData.what === "skin" ? qsTr("Has a new skin")
                                : one.modelData.what === "review" ? (one.modelData.review.answer > 1 ? qsTr("Recommends %1") : qsTr("Doesn't recommend %1")).arg(one.hit.title || "")
                                : qsTr("Commented on your profile")
                            role: "strong"
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                        }
                        Label {
                            id: words
                            visible: text.length > 0
                            width: parent.width
                            text: one.modelData.what === "review" ? one.modelData.review.words || "" : one.modelData.what === "guest" ? one.modelData.words || "" : ""
                            textFormat: Text.PlainText
                            color: Theme.textMuted
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            lineHeight: 1.25
                        }
                        Label {
                            width: parent.width
                            text: PeopleWords.lately(one.modelData.at)
                            role: "small"
                            color: Theme.textDim
                        }
                    }
                }
            }
            Item {
                visible: between.everybody
                width: 1
                height: 6
            }
            // Also what loads the news, whoever's are shown.
            LatelyShelf {
                objectName: "lately"
                visible: between.everybody
                width: parent.width
                onNavigate: (name, args) => between.navigate(name, args)
            }
        }
    }

    Item {
        visible: bothPacks.visible
        width: 1
        height: 26
    }
    Column {
        id: bothPacks
        objectName: "packsOfBoth"
        visible: between.both.length > 0
        width: parent.width
        spacing: 12

        SectionHeading {
            width: parent.width
            title: qsTr("Packs you both have")
            count: between.both.length

            Button {
                objectName: "packsOfBothAll"
                variant: "ghost"
                iconName: "scale"
                text: qsTr("Compare")
                onClicked: between.navigate("person", { id: between.userId, name: between.person.name, compare: true })
            }
        }
        Grid {
            id: grid
            readonly property int across: width >= 660 ? 4 : width >= 460 ? 3 : 2
            width: parent.width
            columns: across
            columnSpacing: 14
            rowSpacing: 18

            Repeater {
                model: between.both.slice(0, grid.across)

                Item {
                    id: tile
                    required property string modelData
                    required property int index
                    readonly property var about: People.revision >= 0 ? People.pack(modelData) : ({})
                    readonly property bool known: about.state === "ready"
                    readonly property bool lit: known && (overTile.hovered || activeFocus)
                    readonly property int theirs: between.hoursIn(between.versus.them, modelData)
                    readonly property int yours: between.hoursIn(between.versus.me, modelData)
                    function go() {
                        if (known)
                            between.navigate("discover", { projectId: modelData.startsWith("curseforge:") ? "cf:" + modelData.slice(11) : modelData.slice(9), type: "modpack" })
                    }

                    objectName: "bothPack-" + index
                    width: Math.floor((grid.width - (grid.across - 1) * grid.columnSpacing) / grid.across)
                    height: cover.height + 50
                    activeFocusOnTab: known
                    Accessible.role: Accessible.Button
                    Accessible.name: tileName.text
                    Accessible.description: tileHours.text
                    Accessible.onPressAction: tile.go()
                    Keys.onReturnPressed: tile.go()
                    Keys.onEnterPressed: tile.go()
                    Keys.onSpacePressed: tile.go()
                    HoverHandler {
                        id: overTile
                        enabled: tile.known
                        cursorShape: Qt.PointingHandCursor
                    }
                    TapHandler {
                        onTapped: tile.go()
                    }
                    Cover {
                        id: cover
                        width: parent.width
                        height: Math.round(width * 0.52)
                        radius: Theme.radiusLg
                        placeholder: Theme.raised
                        decodeSize: Qt.size(480, 270)
                        source: tile.about.state === "loading" ? "" : String(tile.about.picture || "").length > 0 ? tile.about.picture
                              : Scenes.picture(Scenes.suited(tile.modelData, tile.about.title || ""))
                        zoom: tile.lit && !Theme.reduceMotion ? 1.04 : 1
                        Behavior on zoom { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
                    }
                    Rectangle {
                        anchors.fill: cover
                        radius: Theme.radiusLg
                        color: "transparent"
                        border.width: 1
                        border.color: tile.lit ? Theme.onArtLineStrong : Theme.onArtRim
                        FocusRing {
                            visible: tile.activeFocus
                            ringRadius: Theme.radiusLg
                        }
                    }
                    Label {
                        id: tileName
                        y: cover.height + 9
                        width: parent.width
                        text: tile.known ? tile.about.title : tile.about.state === "loading" ? " " : qsTr("A pack no longer listed")
                        role: "strong"
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                    }
                    Label {
                        id: tileHours
                        y: cover.height + 29
                        width: parent.width
                        text: tile.yours > 0 && tile.theirs > 0 ? qsTr("%1, theirs %2", "\"54 hours, theirs 71\": your time in a pack, and a friend's").arg(PeopleWords.hoursLong(tile.yours)).arg(PeopleWords.hours(tile.theirs))
                            : tile.yours > 0 ? PeopleWords.hoursLong(tile.yours) : ""
                        tabular: true
                        color: Theme.textMuted
                    }
                }
            }
        }
    }
}
