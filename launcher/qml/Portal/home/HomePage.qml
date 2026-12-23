import QtQuick
import Portal
import Portal.Backend
import "../instance/InstanceWords.js" as InstanceWords

// Home: one click back into the game, and a glance at what changed since
// last time. Top to bottom: the instance you played last, the ones before it,
// worlds and servers to go straight into, who is online, what needs a
// decision, and how much you played this week.
FocusScope {
    id: page
    // Where a controller starts on the page: Play on the hero.
    readonly property string padStart: "homePlay"

    signal navigate(string page, var args)
    signal openInstance(var instance)
    signal createRequested(string how)

    // Pages that have a backend. Friends is built separately, so nothing in
    // here may name `Friends` unless it is there; the settings and instance
    // pages decide where a click on a row goes.
    readonly property bool friendsOn: App.pages.indexOf("friends") >= 0

    // What the page shows. These follow the backend; a scripted run can set
    // them to try states the mock does not reach on its own.
    property var recents: Feed.recent
    property var entries: Feed.quickPlay
    // What waits for the player is the bell's list, with what cannot wait first: what is put away in one place is away in
    // the other. Compared as text, so the rows are only made again when one of them says something else.
    readonly property string waitingText: JSON.stringify(Notices.asking)
    property var attention: JSON.parse(waitingText)
    property var friends: friendsOn && Friends.signedIn ? Friends.online : []

    // Empty only once the instances have been read: they come in after the window opens.
    readonly property bool empty: Library.loaded && Library.count === 0
    readonly property var heroInstance: recents.length > 0 ? recents[0] : null
    readonly property var shelfInstances: recents.slice(1)

    readonly property int gutter: 28
    readonly property real usable: Math.max(320, width - gutter * 2)
    readonly property bool twoColumns: usable >= 720
    readonly property int columnGap: 44
    // On a wide window friends and the week sit side by side next to the lists.
    readonly property bool threeColumns: usable >= 1240
    // Wider still, the lists take half the page and lay their rows two across,
    // so the room goes to more of them on one screen instead of to longer rows.
    readonly property bool wide: usable >= 1480
    readonly property int listColumns: wide ? 2 : 1
    readonly property real leftWidth: wide ? Math.round((usable - columnGap) * 0.5) : threeColumns ? Math.round((usable - columnGap * 2) * 0.44) : twoColumns ? Math.round((usable - columnGap) * 0.58) : usable
    readonly property real rightWidth: twoColumns ? usable - columnGap - leftWidth : usable
    readonly property real sideWidth: threeColumns ? Math.floor((rightWidth - columnGap) / 2) : rightWidth
    // Tall enough to lead the page, short enough that the lists below it start on the first screen.
    readonly property real heroHeight: Math.round(Math.max(320, Math.min(500, height * 0.44, usable * 0.38)))

    // Friends in a pack you have come first, then the rest who are playing,
    // then everyone who is just online.
    readonly property var friendRows: {
        const rank = f => f.presence === "playing" ? (f.instanceId && Library.byId(f.instanceId) ? 0 : 1) : 2
        const list = []
        for (let i = 0; i < friends.length; i++)
            list.push({ friend: friends[i], order: rank(friends[i]) * 10000 + i })
        list.sort((a, b) => a.order - b.order)
        return list.slice(0, 5).map(e => e.friend)
    }

    // Until the instances have been read there is nothing to lead with, and nothing to say about them.
    readonly property bool waiting: heroInstance === null && (!Library.loaded || (!empty && Feed.scanned === false))

    // Three are a glance. The rest is one press away, in the bell.
    readonly property var attentionRows: attention.slice(0, 3)

    // The keyboard moved to a row: it is brought into view and said, since the focus itself stays on the list.
    function arrive(row) {
        page.reveal(row)
        const more = String(row.Accessible.description || "")
        row.Accessible.announce(row.Accessible.name + (more.length > 0 ? ". " + more : ""))
    }

    function friendsIn(instance) {
        return instance ? friends.filter(f => f.presence === "playing" && f.instanceId === instance.instanceId) : []
    }

    function act(item) {
        if (item.act === "update" && item.weight === "quiet" && item.fold === "updates") {
            // One run per instance, each in the queue and each one step in its History.
            for (const key of item.keys)
                Updates.start(key.slice("updates.".length), [])
        } else if (item.type !== "group") {
            Notices.open(item.key)
        } else if (item.foldedPage.length > 0) {
            page.navigate(item.foldedPage, item.foldedArgs)
        } else {
            Notices.showList()
        }
    }

    // New instance: the Library's own dialog, built the first time it is asked for.
    // The other ways in go through the shell (the older dialogs or Discover).
    function create(how) {
        if (how !== "create") {
            how === "launchers" && App.pages.indexOf("onboarding") >= 0 ? Setup.begin("import") : page.createRequested(how)
        } else if (creator.item) {
            creator.item.open()
        } else {
            creator.active = true
        }
    }

    function join(friend) {
        // Into a world of their own: the notice that follows says how far it is.
        if ((friend.world || "").length > 0) {
            Friends.join(friend.userId)
            return
        }
        const inst = Library.byId(friend.instanceId)
        if (!inst)
            return
        Friends.join(friend.userId)
        App.toast("info", qsTr("Joining %1").arg(friend.name), qsTr("%1 is starting and connects to the same server.").arg(inst.name))
    }

    function showMenu(instance, anchor, x, y) {
        // The menu and what it opens are read from disk the first time one is asked for.
        menuSlot.active = true
        menuSlot.item.instance = instance
        menuSlot.item.popup(anchor, x, y)
    }

    // Brings an item into view when the keyboard lands on it. A control can
    // ask for room above itself with `revealAbove` (the week chart does, for
    // the card that opens over it).
    function reveal(item) {
        const p = item.mapToItem(flick.contentItem, 0, 0)
        const top = p.y - 20 - (item.revealAbove || 0)
        const bottom = p.y + item.height + 20
        const last = Math.max(0, flick.contentHeight - flick.height)
        let y = flick.contentY
        if (top < y)
            // Near the top of the page the hero belongs in view with it.
            y = top < 240 ? 0 : top
        else if (bottom > y + flick.height)
            y = bottom - flick.height
        y = Math.max(0, Math.min(last, y))
        if (Math.abs(y - flick.contentY) < 1)
            return
        glide.to = y
        glide.restart()
    }

    // The row a list has the keyboard on, or the list itself.
    function focusTarget(item) {
        return item.currentItem && item.currentItem.visible ? item.currentItem : item
    }

    // For a scripted run: where the page is scrolled and whether what has the
    // keyboard is on screen.
    function probe() {
        const win = page.Window.window
        const item = win ? win.activeFocusItem : null
        const out = { scrollY: Math.round(flick.contentY), maxScroll: Math.round(Math.max(0, flick.contentHeight - flick.height)) }
        if (item) {
            const target = focusTarget(item)
            const p = target.mapToItem(flick, 0, 0)
            out.focus = item.objectName || ""
            out.inView = p.y >= -1 && p.y + target.height <= flick.height + 1
        }
        return out
    }

    // The Keep playing row, so a scripted run can page it the way the arrows do.
    property Item shelf: null
    function shelfPage(direction) {
        if (shelf)
            shelf.pageBy(direction)
    }

    function scrollBy(distance) {
        glide.to = Math.max(0, Math.min(Math.max(0, flick.contentHeight - flick.height), flick.contentY + distance))
        glide.restart()
    }

    onVisibleChanged: {
        if (!visible)
            return
        Feed.refresh()
    }
    Component.onCompleted: if (visible) Feed.refresh()

    Keys.onPressed: event => {
        switch (event.key) {
        case Qt.Key_PageDown: scrollBy(flick.height * 0.85); break
        case Qt.Key_PageUp: scrollBy(-flick.height * 0.85); break
        case Qt.Key_Home: scrollBy(-flick.contentHeight); break
        case Qt.Key_End: scrollBy(flick.contentHeight); break
        default: return
        }
        event.accepted = true
    }

    // Whether the keyboard was inside the page the last time it moved.
    property bool focusInside: false

    Connections {
        target: page.Window.window
        function onActiveFocusItemChanged() {
            const item = page.Window.window.activeFocusItem
            let inside = false
            for (let p = item ? item.parent : null; p; p = p.parent) {
                if (p === flick.contentItem) {
                    inside = true
                    break
                }
            }
            const entered = inside && !page.focusInside
            page.focusInside = inside
            if (!inside || !page.visible || item.focusReason === Qt.MouseFocusReason)
                return
            // Coming back to the page hands the keyboard to whatever had it last. That
            // is not somebody walking there with Tab, so the page stays where it was scrolled.
            if (entered && item.focusReason !== Qt.TabFocusReason && item.focusReason !== Qt.BacktabFocusReason)
                return
            page.reveal(page.focusTarget(item))
        }
    }

    NumberAnimation {
        id: glide
        target: flick
        property: "contentY"
        duration: Theme.slow
        easing.type: Easing.BezierSpline
        easing.bezierCurve: Theme.emphasized
    }

    Loader {
        id: menuSlot
        readonly property var shownFor: item !== null && item.opened ? item.instance : null
        active: false
        source: active ? "../library/InstanceMenu.qml" : ""
    }
    Connections {
        target: menuSlot.item
        ignoreUnknownSignals: true
        function onOpenRequested(instance) {
            page.openInstance(instance)
        }
        function onPackVersionsRequested(instance) {
            page.navigate("discover", {
                projectId: InstanceWords.packProjectKey(instance.pack), type: "modpack",
                projectTab: "versions", packInstanceId: instance.instanceId
            })
        }
        function onPersonalizeRequested(instance) {
            if (personalize.item) {
                personalize.item.show(instance)
            } else {
                personalize.target = instance
                personalize.active = true
            }
        }
        function onNewGroupRequested(instance) {
            groupMaker.target = instance
            if (groupMaker.item) {
                groupMaker.item.joining = [instance]
                groupMaker.item.create()
            } else
                groupMaker.active = true
        }
    }

    // The library's own dialogs, loaded the first time the menu asks for one.
    Loader {
        id: personalize
        property var target: null
        active: false
        source: "../library/PersonalizeDialog.qml"
        onLoaded: item.show(target)
    }
    Loader {
        id: groupMaker
        property var target: null
        active: false
        source: "../library/GroupDialog.qml"
        onLoaded: {
            item.joining = target ? [target] : []
            item.create()
        }
    }
    Connections {
        target: groupMaker.item
        ignoreUnknownSignals: true
        function onCreated(name) {
            if (groupMaker.target)
                Library.setGroup(groupMaker.target, name)
            groupMaker.target = null
        }
    }
    Loader {
        id: creator
        active: false
        source: "../library/CreateInstanceDialog.qml"
        onLoaded: item.open()
    }
    Connections {
        target: creator.item
        ignoreUnknownSignals: true
        function onCreated(instance) {
            page.openInstance(instance)
            const leftOut = instance.leftOut ? instance.leftOut() : ""
            App.toast("success", qsTr("%1 is ready").arg(instance.name),
                      leftOut.length > 0 ? qsTr("Left out of the zip, to keep your PC safe: %1. Set them yourself in the instance's settings if you trust where it came from.").arg(leftOut)
                                         : instance.fetching ? qsTr("Its game files are downloading in the background. Press Play whenever you like.") : qsTr("Press Play to download the game and start."))
        }
    }

    Flickable {
        id: flick
        objectName: "homeScroll"
        anchors.fill: parent
        contentWidth: width
        contentHeight: (page.empty ? welcome.height : sections.height) + 24 + 44
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick

        // Content can get shorter under a scrolled view: a list empties, the window grows.
        function settle() {
            const last = Math.max(0, contentHeight - height)
            if (contentY > last)
                contentY = last
        }
        onContentHeightChanged: settle()
        onHeightChanged: settle()

        Connections {
            target: page
            function onEmptyChanged() {
                glide.stop()
                flick.contentY = 0
            }
        }

        SmoothWheel {
            flickable: flick
        }

        ScrollBar.vertical: ScrollBar {}

        Loader {
            id: welcome
            y: 24
            width: flick.width
            active: page.empty
            visible: active
            focus: page.empty
            sourceComponent: HomeWelcome {
                gutter: page.gutter
                room: flick.height
                focus: true
                onRequested: how => page.create(how)
            }
        }

        // The same shapes the shell shows while a page is built, until the library has been read.
        Loader {
            active: page.waiting
            width: flick.width
            height: flick.height
            source: active ? "../shell/PageSkeleton.qml" : ""
            onLoaded: item.page = "home"
        }

        Loader {
            id: sections
            y: 24
            width: flick.width
            active: !page.empty
            visible: active
            opacity: page.waiting ? 0 : 1
            focus: !page.empty
            sourceComponent: Column {
                spacing: 32

                HomeHero {
                    id: hero
                    objectName: "homeHero"
                    x: page.gutter
                    width: page.usable
                    height: Math.max(page.heroHeight, neededHeight)
                    visible: page.heroInstance !== null
                    focus: true
                    instance: page.heroInstance
                    // Reading quickPlay is what makes this follow a server answering.
                    targets: {
                        Feed.quickPlay
                        return page.heroInstance ? Feed.quickPlayFor(page.heroInstance.instanceId) : []
                    }
                    pending: page.heroInstance ? (Feed.pending[page.heroInstance.instanceId] || null) : null
                    friends: page.friendsIn(page.heroInstance)
                    onOpened: page.openInstance(page.heroInstance)
                    onQuickPlay: entry => Feed.play(entry)
                    onMenuRequested: (anchor, x, y) => page.showMenu(page.heroInstance, anchor, x, y)
                }

                HomeShelf {
                    objectName: "homeShelfRoot"
                    Component.onCompleted: page.shelf = this
                    width: parent.width
                    visible: page.shelfInstances.length > 0
                    gutter: page.gutter
                    instances: page.shelfInstances
                    friends: page.friends
                    menuInstance: menuSlot.shownFor
                    onOpened: instance => page.openInstance(instance)
                    onMenuRequested: (instance, anchor, x, y) => page.showMenu(instance, anchor, x, y)
                    onLibraryRequested: page.navigate("library", {})
                }

                Item {
                    x: page.gutter
                    width: page.usable
                    height: page.twoColumns ? Math.max(mainColumn.height, sideColumn.height) : mainColumn.height + sideColumn.height + (mainColumn.height > 0 ? 40 : 0)

                    Column {
                        id: mainColumn
                        width: page.leftWidth
                        spacing: 36

                        Column {
                            width: parent.width

                            HomeSection {
                                width: parent.width
                                title: qsTr("Quick play")
                                reason: qsTr("Starts the game inside a world or server")
                            }
                            // Before any world or server has been played (and once the
                            // backend has looked: it reads them off the main thread).
                            HomeEmpty {
                                objectName: "homeQuickEmpty"
                                visible: page.entries.length === 0 && Feed.scanned !== false
                                width: parent.width
                                iconName: "earth"
                                text: qsTr("Worlds and servers you play show up here, one click from the game.")
                            }
                            GridView {
                                id: quickList
                                objectName: "homeQuick"
                                x: -10
                                width: parent.width + 20
                                height: Math.ceil(count / page.listColumns) * cellHeight
                                cellWidth: Math.floor(width / page.listColumns)
                                cellHeight: 64
                                interactive: false
                                keyNavigationEnabled: true
                                activeFocusOnTab: true
                                model: page.entries
                                visible: count > 0

                                Accessible.role: Accessible.List
                                Accessible.name: qsTr("Quick play")

                                onCurrentIndexChanged: if (activeFocus && currentItem) page.arrive(currentItem)
                                // Held down is one press.
                                function play(event) {
                                    if (!event.isAutoRepeat)
                                        Feed.play(page.entries[currentIndex])
                                }
                                Keys.onReturnPressed: event => play(event)
                                Keys.onEnterPressed: event => play(event)
                                Keys.onSpacePressed: event => play(event)

                                delegate: HomeQuickRow {
                                    required property var modelData
                                    required property int index
                                    objectName: "homeQuickRow" + index
                                    width: quickList.cellWidth
                                    entry: modelData
                                    current: quickList.activeFocus && GridView.isCurrentItem
                                    onActivated: Feed.play(modelData)
                                }
                            }
                        }

                        Column {
                            width: parent.width
                            visible: page.attentionRows.length > 0

                            HomeSection {
                                width: parent.width
                                title: qsTr("Needs attention")
                                detail: String(page.attention.length)

                                Button {
                                    objectName: "homeAttentionAll"
                                    visible: page.attention.length > page.attentionRows.length
                                    size: "sm"
                                    variant: "ghost"
                                    text: qsTr("Show all")
                                    onClicked: Notices.showList()
                                    Keys.onReturnPressed: clicked()
                                    Keys.onEnterPressed: clicked()
                                    Accessible.onPressAction: clicked()
                                }
                            }
                            GridView {
                                id: attentionList
                                objectName: "homeAttention"
                                x: -10
                                width: parent.width + 20
                                height: Math.ceil(count / page.listColumns) * cellHeight
                                cellWidth: Math.floor(width / page.listColumns)
                                // How many rows hold a sentence of two lines.
                                property int tallRows: 0
                                cellHeight: tallRows > 0 ? 78 : 60
                                interactive: false
                                keyNavigationEnabled: true
                                activeFocusOnTab: true
                                model: page.attentionRows

                                Accessible.role: Accessible.List
                                Accessible.name: qsTr("Needs attention")

                                // The row's own button, or its "Not now" when the arrows went there.
                                function enter(event) {
                                    if (!event.isAutoRepeat && currentItem)
                                        currentItem.press()
                                }
                                onCurrentIndexChanged: if (activeFocus && currentItem) page.arrive(currentItem)
                                Keys.onReturnPressed: event => enter(event)
                                Keys.onEnterPressed: event => enter(event)
                                Keys.onSpacePressed: event => enter(event)
                                Keys.onDeletePressed: event => {
                                    if (!event.isAutoRepeat && currentItem)
                                        currentItem.putAway()
                                }

                                delegate: HomeAttentionRow {
                                    required property var modelData
                                    width: attentionList.cellWidth
                                    height: attentionList.cellHeight
                                    onTallChanged: attentionList.tallRows += tall ? 1 : -1
                                    Component.onDestruction: if (tall && attentionList) attentionList.tallRows -= 1
                                    item: modelData
                                    current: attentionList.activeFocus && GridView.isCurrentItem
                                    onActed: page.act(modelData)
                                }
                            }
                        }

                        // Nothing waiting: one quiet line instead of an empty section.
                        Row {
                            objectName: "homeCaughtUp"
                            // Said only once everything has been looked at.
                            visible: page.attentionRows.length === 0 && Library.loaded && Feed.scanned !== false
                            height: 28
                            spacing: 10

                            Label {
                                text: page.leftWidth >= 400 ? qsTr("Nothing waiting: no updates, invites or problems.") : qsTr("Nothing waiting")
                                role: "strong"
                                color: Theme.textMuted
                                anchors.verticalCenter: parent.verticalCenter
                            }
                        }
                    }

                    Item {
                        id: sideColumn
                        x: page.twoColumns ? page.leftWidth + page.columnGap : 0
                        y: page.twoColumns ? 0 : mainColumn.height + (mainColumn.height > 0 ? 40 : 0)
                        width: page.rightWidth
                        // Without friends the week has the column to itself.
                        height: page.threeColumns ? Math.max(friendsBlock.height, weekBlock.visible ? weekBlock.height : 0)
                                                  : friendsBlock.height + (weekBlock.visible ? (page.friendsOn ? 40 : 0) + weekBlock.height : 0)

                        Loader {
                            id: friendsBlock
                            active: page.friendsOn
                            width: page.sideWidth

                            sourceComponent: Column {
                                HomeSection {
                                    width: parent.width
                                    title: qsTr("Friends online")
                                    detail: page.friends.length > 0 ? String(page.friends.length) : ""

                                    Button {
                                        objectName: "homeFriendsLink"
                                        size: "sm"
                                        variant: "ghost"
                                        text: qsTr("All friends")
                                        trailingIconName: "arrow-right"
                                        onClicked: page.navigate("friends", {})
                                        Keys.onReturnPressed: clicked()
                                        Keys.onEnterPressed: clicked()
                                        Accessible.onPressAction: clicked()
                                    }
                                }
                                ListView {
                                    id: friendList
                                    objectName: "homeFriends"
                                    x: -10
                                    width: parent.width + 20
                                    height: contentHeight
                                    visible: count > 0
                                    interactive: false
                                    keyNavigationEnabled: true
                                    activeFocusOnTab: true
                                    model: page.friendRows

                                    Accessible.role: Accessible.List
                                    Accessible.name: qsTr("Friends online")

                                    // Join when the row offers it, the friend's page otherwise.
                                    function enter(event) {
                                        if (event.isAutoRepeat || !currentItem)
                                            return
                                        const f = page.friendRows[currentIndex]
                                        if (currentItem.canJoin)
                                            page.join(f)
                                        else
                                            page.navigate("friends", { userId: f.userId })
                                    }
                                    onCurrentIndexChanged: if (activeFocus && currentItem) page.arrive(currentItem)
                                    Keys.onReturnPressed: event => enter(event)
                                    Keys.onEnterPressed: event => enter(event)
                                    Keys.onSpacePressed: event => enter(event)
                                    // A row with Join still opens the friend's page, as a click on the row does.
                                    Keys.onPressed: event => {
                                        if (event.key === Qt.Key_Menu && currentIndex >= 0) {
                                            page.navigate("friends", { userId: page.friendRows[currentIndex].userId })
                                            event.accepted = true
                                        }
                                    }

                                    delegate: HomeFriendRow {
                                        required property var modelData
                                        required property int index
                                        objectName: "homeFriendRow" + index
                                        width: friendList.width
                                        friend: modelData
                                        current: friendList.activeFocus && ListView.isCurrentItem
                                        onActivated: page.navigate("friends", { userId: modelData.userId })
                                        onJoinRequested: page.join(modelData)
                                    }
                                }
                                Label {
                                    visible: page.friends.length > page.friendRows.length
                                    topPadding: 6
                                    text: qsTr("and %1 more online").arg(page.friends.length - page.friendRows.length)
                                    role: "small"
                                    color: Theme.textDim
                                }
                                HomeEmpty {
                                    objectName: "homeFriendsEmpty"
                                    visible: page.friends.length === 0
                                    width: parent.width
                                    // The same state, and the same way out, as the Friends page.
                                    readonly property bool portal: Together.available && Friends.source !== "modrinth"
                                    readonly property string step: !portal || Friends.signedIn ? ""
                                                                 : Together.state === "noAccount" ? "noAccount"
                                                                 : Together.state === "failed" && Together.accountStale ? "stale"
                                                                 : Together.state === "failed" && Together.downForAll.length > 0 ? "down"
                                                                 : Together.state === "failed" ? "failed"
                                                                 : Together.state === "connecting" ? "connecting"
                                                                 : "off"
                                    iconName: Friends.signedIn || step === "connecting" ? "users" : step === "noAccount" ? "user-plus" : step === "off" ? "power" : step === "down" ? "activity" : "log-in"
                                    text: Friends.signedIn ? qsTr("Nobody is online right now. Friends who start playing show up here.")
                                        : step === "noAccount" ? qsTr("Add your Minecraft account to see who is online.")
                                        : step === "stale" ? qsTr("Sign in to Minecraft again and your friends come back.")
                                        : step === "down" ? (Together.downForAll === "portal" ? qsTr("Portal's friends are down for everyone right now. They come back by themselves.")
                                                                                              : qsTr("Minecraft's sign-in is down for everyone right now, so friends are not shown."))
                                        : step === "failed" ? qsTr("Portal could not sign you in, so friends are not shown.")
                                        : step === "connecting" ? qsTr("Signing in to Portal.")
                                        : step === "off" ? (Together.introduced ? qsTr("Your Portal account is switched off. Switch it on to see who is online.")
                                                                               : qsTr("See who is online and join their worlds, with your Minecraft account."))
                                        : qsTr("Sign in to Modrinth to see who is online and what they are playing.")
                                    actionText: Friends.signedIn || step === "connecting" ? ""
                                              : step === "noAccount" ? qsTr("Add an account")
                                              : step === "stale" ? qsTr("Sign in again")
                                              : step === "down" ? qsTr("See status")
                                              : step === "failed" ? qsTr("Try again")
                                              : step === "off" ? (Together.introduced ? qsTr("Switch on") : qsTr("Take a look"))
                                              : qsTr("Open Friends")
                                    onAction: {
                                        if (step === "noAccount")
                                            page.navigate("settings", { section: "accounts" })
                                        else if (step === "stale")
                                            page.navigate("signInAgain", {})
                                        else if (step === "down")
                                            App.openExternal("https://portallauncher.com/status")
                                        else if (step === "failed")
                                            Together.retry()
                                        else if (step === "off" && Together.introduced)
                                            Together.enabled = true
                                        else
                                            page.navigate("friends", {})
                                    }
                                }
                            }
                        }

                        HomeWeek {
                            id: weekBlock
                            x: page.threeColumns && page.friendsOn ? page.sideWidth + page.columnGap : 0
                            y: page.threeColumns || !page.friendsOn ? 0 : friendsBlock.height + 40
                            width: page.friendsOn ? page.sideWidth : page.rightWidth
                            // With nothing played yet the chart shows its own empty state.
                            days: Feed.week
                            total: Feed.weekTotal
                            previous: Feed.lastWeekTotal
                            favorite: Feed.weekTop
                            onOpened: instance => page.openInstance(instance)
                            statsAvailable: App.pages.indexOf("stats") >= 0
                            onStatsRequested: page.navigate("stats", {})
                        }
                    }
                }
            }
        }
    }
}
