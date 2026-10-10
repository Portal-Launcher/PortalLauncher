import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format
import "PaletteData.js" as PaletteData

// Ctrl+K: type to find an instance, a world, a server, a mod, a page, a setting,
// a friend or an action, Enter to run it. Call summon() to open it; warm() builds
// it ahead of time.
T.Popup {
    id: commander

    signal navigate(string page, var args)
    signal openInstance(var instance)
    signal newInstanceRequested()
    signal accountsRequested()

    property var results: []
    property real listHeight: 0

    // The library, read once per opening: lower-cased text to match against and
    // the order of the last time each was played. Typing only filters it.
    property var index: []
    property int indexRevision: -1

    // True while it is being shown once, off screen, to get everything built.
    property bool warming: false
    property bool warmed: false

    readonly property var commands: [
        { title: qsTr("New instance"), hint: qsTr("Create from scratch"), icon: "plus", keys: "Ctrl N", run: () => commander.newInstanceRequested() },
        { title: qsTr("Browse modpacks"), hint: qsTr("Modrinth, CurseForge and more"), icon: "compass", keys: "", run: () => available("discover") ? commander.navigate("discover", {}) : App.openLegacy("browse") },
        { title: qsTr("Import a file or link"), hint: qsTr(".mrpack, .zip, share code"), icon: "download", keys: "", run: () => App.openLegacy("import") },
        { title: qsTr("Bring in from another launcher"), hint: qsTr("Prism, MultiMC, CurseForge, Modrinth and more"), icon: "arrow-right-left", keys: "", run: () => available("onboarding") ? Setup.begin("import") : App.openLegacy("launchers") },
        { title: qsTr("Manage accounts"), hint: qsTr("Sign in, switch or remove"), icon: "user-round", keys: "", run: () => commander.accountsRequested() },
        { title: qsTr("Join a friend's shared pack"), hint: "", icon: "users", keys: "", run: () => App.openLegacy("join") },
        { title: qsTr("Change skin"), hint: qsTr("Open the wardrobe"), icon: "shirt", keys: available("wardrobe") ? "Ctrl 4" : "", run: () => available("wardrobe") ? commander.navigate("wardrobe", {}) : App.openLegacy("skins") },
        { title: Theme.dark ? qsTr("Switch to light appearance") : qsTr("Switch to dark appearance"), hint: "", icon: Theme.dark ? "sun" : "moon", keys: "", run: () => Theme.dark = !Theme.dark },
        { title: qsTr("Open the instances folder"), hint: "", icon: "folder-open", keys: "", run: () => App.openLegacy("instancesFolder") },
        { title: qsTr("Check for launcher updates"), hint: "", icon: "refresh-cw", keys: "", run: () => App.openLegacy("update") },
        { title: Settings.advanced ? qsTr("Hide advanced settings") : qsTr("Show advanced settings"), hint: qsTr("The options a guide or a pack author may ask for"), icon: "wrench", keys: "", run: () => Settings.advanced = !Settings.advanced },
        { title: qsTr("Run first-time setup again"), hint: qsTr("Sign in, bring instances over, appearance"), icon: "sparkles", keys: "", run: () => Setup.begin("fresh") },
        { title: qsTr("Show the welcome screen again"), hint: qsTr("What changed in the new Portal"), icon: "door-open", keys: "", run: () => Setup.begin("returning") }
    ]

    readonly property var pageEntries: [
        { page: "home", title: qsTr("Home"), icon: "house", keys: "Ctrl 1" },
        { page: "library", title: qsTr("Library"), icon: "library-big", keys: "Ctrl 2" },
        { page: "discover", title: qsTr("Discover"), icon: "compass", keys: "Ctrl 3" },
        { page: "wardrobe", title: qsTr("Wardrobe"), icon: "shirt", keys: "Ctrl 4" },
        { page: "friends", title: qsTr("Friends"), icon: "users", keys: "Ctrl 5" },
        { page: "settings", title: qsTr("Settings"), icon: "settings", keys: "Ctrl ," }
    ]
    readonly property var settingsList: PaletteData.settingsEntries().map(e => ({ title: e.title, hint: e.hint, section: e.section, text: e.text, hay: e.text.toLowerCase() }))
    // The same for what is searched on every key: made when the commands change, not per key.
    readonly property var commandHay: commands.map(c => (c.title + " " + c.hint).toLowerCase())
    readonly property var pageHay: pageEntries.map(p => p.title.toLowerCase())

    // Pages without a backend yet (App.pages) are not offered here.
    function available(page) {
        return App.pages.indexOf(page) >= 0
    }

    // Every word typed must appear somewhere; earlier and tighter matches rank higher.
    // `hay` is already lower case (so are the words), which is why nothing here changes case.
    function score(hay, words) {
        let total = 0
        for (const w of words) {
            const at = hay.indexOf(w)
            if (at < 0)
                return -1
            total += at === 0 ? 3 : hay.charAt(at - 1) === " " ? 2 : 1
        }
        return total
    }

    // Reads the library once and puts it in the order it was last played.
    function buildIndex() {
        if (indexRevision === Library.revision && index.length === Library.count)
            return
        const all = Library.all
        const entries = []
        for (let i = 0; i < all.length; i++) {
            const inst = all[i]
            entries.push({ inst: inst, hay: (inst.name + " " + inst.mcVersion + " " + inst.loader).toLowerCase(), last: inst.lastPlayed })
        }
        entries.sort((a, b) => b.last - a.last)
        index = entries
        indexRevision = Library.revision
    }

    // The best few matches in the index. It is already in recency order, so a
    // tie goes to whatever was played last.
    function topInstances(words, limit) {
        if (words.length === 0)
            return index.slice(0, limit)
        const best = []
        const count = words.length
        const first = words[0]
        for (let i = 0; i < index.length; i++) {
            const entry = index[i]
            const hay = entry.hay
            // The first word is the one that turns most entries away, so it is looked at first.
            let at = hay.indexOf(first)
            if (at < 0)
                continue
            let s = at === 0 ? 3 : hay.charCodeAt(at - 1) === 32 ? 2 : 1
            for (let k = 1; k < count; k++) {
                at = hay.indexOf(words[k])
                if (at < 0) {
                    s = -1
                    break
                }
                s += at === 0 ? 3 : hay.charCodeAt(at - 1) === 32 ? 2 : 1
            }
            if (s < 0 || (best.length === limit && s <= best[best.length - 1].s))
                continue
            let place = best.length
            while (place > 0 && best[place - 1].s < s)
                place--
            best.splice(place, 0, { s: s, e: entry })
            if (best.length > limit)
                best.pop()
        }
        return best.map(b => b.e)
    }

    function refresh() {
        const words = input.text.toLowerCase().split(/\s+/).filter(w => w.length > 0)
        const typed = words.length > 0
        const out = []
        // Mods come after the pages and actions: a word like "create" is more often one of those.
        const mods = []

        for (const e of topInstances(words, typed ? 6 : 4)) {
            const inst = e.inst
            out.push({
                section: typed ? qsTr("Instances") : qsTr("Jump back in"),
                title: inst.name,
                hint: inst.mcVersion + "  " + inst.loader + "  " + Format.ago(inst.lastPlayed),
                icon: "",
                image: inst.icon,
                keys: qsTr("Play"),
                run: () => Library.launch(inst),
                alt: () => commander.openInstance(inst)
            })
        }

        // Inside the instances: worlds and servers start the game there, a mod opens where it lives.
        if (typed) {
            for (const hit of Palette.find(input.text, 4)) {
                const inst = Library.byId(hit.instanceId)
                if (!inst)
                    continue
                if (hit.kind === "world") {
                    out.push({
                        section: qsTr("Worlds"), title: hit.name, hint: qsTr("in %1").arg(hit.instanceName), icon: "earth", image: "", keys: qsTr("Play"),
                        run: () => Feed.play({ instanceId: hit.instanceId, kind: "world", name: hit.name, folder: hit.key }),
                        alt: () => commander.navigate("instance", { id: hit.instanceId, tab: "worlds" })
                    })
                } else if (hit.kind === "server") {
                    out.push({
                        section: qsTr("Servers"), title: hit.name, hint: hit.name === hit.key ? qsTr("in %1").arg(hit.instanceName) : qsTr("%1, in %2").arg(hit.key).arg(hit.instanceName),
                        icon: "server", image: "", keys: qsTr("Play"),
                        run: () => Feed.play({ instanceId: hit.instanceId, kind: "server", name: hit.name, address: hit.key }),
                        alt: () => commander.navigate("instance", { id: hit.instanceId, tab: "servers" })
                    })
                } else {
                    mods.push({
                        section: qsTr("Mods"), title: hit.name, hint: hit.off ? qsTr("switched off, in %1").arg(hit.instanceName) : qsTr("in %1").arg(hit.instanceName),
                        icon: "package", image: "", keys: "",
                        run: () => commander.navigate("instance", { id: hit.instanceId, tab: "content" }),
                        alt: null
                    })
                }
            }
        }

        let count = 0
        for (const p of pageEntries) {
            // Settings can always be asked for: until it is rebuilt the shell opens the older dialog.
            if ((!available(p.page) && p.page !== "settings") || (typed && score(pageHay[pageEntries.indexOf(p)], words) < 0))
                continue
            if (++count > (typed ? 4 : 6))
                break
            out.push({ section: qsTr("Pages"), title: p.title, hint: "", icon: p.icon, image: "", keys: p.keys, run: () => commander.navigate(p.page, {}), alt: null })
        }

        count = 0
        for (let ci = 0; ci < commands.length; ci++) {
            const c = commands[ci]
            if (typed && score(commandHay[ci], words) < 0)
                continue
            if (++count > (typed ? 5 : 5))
                break
            out.push({ section: qsTr("Actions"), title: c.title, hint: c.hint, icon: c.icon, image: "", keys: c.keys, run: c.run, alt: null })
        }

        if (typed && available("settings")) {
            count = 0
            for (const s of settingsList) {
                if (score(s.hay, words) < 0)
                    continue
                if (++count > 5)
                    break
                out.push({ section: qsTr("Settings"), title: s.title, hint: s.hint, icon: "settings", image: "", keys: "", run: () => commander.navigate("settings", { section: s.section }), alt: null })
            }
        }

        for (const m of mods)
            out.push(m)

        if (typed && available("friends")) {
            count = 0
            for (const f of Friends.all) {
                if (score(f.name.toLowerCase(), words) < 0)
                    continue
                if (++count > 4)
                    break
                out.push({
                    section: qsTr("Friends"),
                    title: f.name,
                    hint: f.presence === "playing" ? qsTr("Playing now") : f.presence === "offline" ? qsTr("Offline") : qsTr("Online"),
                    icon: "user-round",
                    image: f.avatar,
                    keys: "",
                    run: () => commander.navigate("friends", {}),
                    alt: null
                })
            }
        }

        let h = 12
        for (let i = 0; i < out.length; i++)
            h += i === 0 || out[i - 1].section !== out[i].section ? 70 : 44
        listHeight = out.length > 0 ? h : 220
        results = out
        list.currentIndex = 0
        list.positionViewAtBeginning()
    }

    // For scripted runs: the average cost, in milliseconds, of working out the results for each
    // of `texts`, `runs` times over. The list that shows them is not part of it.
    function bench(texts, runs) {
        buildIndex()
        const saved = input.text
        const per = []
        for (const text of texts) {
            input.text = text
            const t0 = Date.now()
            for (let i = 0; i < runs; i++)
                refresh()
            per.push({ text: text, ms: (Date.now() - t0) / runs })
        }
        input.text = saved
        refresh()
        return per
    }

    function runCurrent(alternate) {
        const r = results[list.currentIndex]
        if (!r)
            return
        close()
        if (alternate && r.alt)
            r.alt()
        else
            r.run()
    }

    // Opens it. A warm-up in progress is cut short first.
    function summon() {
        if (warming) {
            warming = false
            close()
            Qt.callLater(open)
            return
        }
        open()
    }

    // Shows it once where nobody can see it, so the first real opening finds the
    // items built and the shadow drawn. Meant for a quiet moment after start.
    function warm() {
        if (warmed || visible)
            return
        warmed = true
        buildIndex()
        Palette.refresh()
        input.clear()
        refresh()
        warming = true
        open()
        warmDone.restart()
    }

    Timer {
        id: warmDone
        interval: 140
        onTriggered: {
            if (!commander.warming)
                return
            commander.close()
            commander.warming = false
        }
    }

    parent: T.Overlay.overlay
    readonly property real top: Math.max(48, Math.round(parent.height * 0.14))
    x: warming ? -width - 100 : Math.round((parent.width - width) / 2)
    y: top
    width: Math.min(620, parent.width - 48)
    // Never taller than the room under it, however many results there are.
    implicitHeight: Math.max(160, Math.min(63 + listHeight + 41, parent.height - top - 24))
    modal: !warming
    focus: !warming
    padding: 0
    closePolicy: warming ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

    onAboutToShow: {
        if (warming)
            return
        input.clear()
        buildIndex()
        Palette.refresh()
        refresh()
        input.forceActiveFocus()
    }

    // What is inside the instances is read off the main thread when the palette opens.
    // When that brings something new, an open palette with text in it looks again.
    Connections {
        target: Palette
        function onChanged() {
            if (commander.visible && !commander.warming && input.text.length > 0)
                commander.refresh()
        }
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
            NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
    }

    T.Overlay.modal: Rectangle {
        color: Theme.scrim

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }
    }

    background: Item {
        RectangularShadow {
            anchors.fill: panel
            offset.y: 24
            radius: panel.radius
            blur: 60
            color: Qt.rgba(0, 0, 0, Theme.dark ? 0.6 : 0.25)
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusXl
            color: Theme.surface
            border.width: 1
            border.color: Theme.lineStrong
        }
    }

    contentItem: Item {
        Icon {
            x: 20
            y: 22
            name: "search"
            size: 18
            color: Theme.textMuted
        }
        TextInput {
            id: input
            objectName: "paletteInput"
            x: 52
            y: 0
            width: parent.width - 72
            height: 62
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.text
            selectionColor: Theme.alpha(Theme.accent, 0.4)
            selectedTextColor: Theme.text
            font.family: Theme.fontUi
            font.pixelSize: 16
            clip: true
            onTextEdited: commander.refresh()

            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Search or run a command")

            Keys.onDownPressed: list.incrementCurrentIndex()
            Keys.onUpPressed: list.decrementCurrentIndex()
            Keys.onReturnPressed: event => commander.runCurrent(event.modifiers & Qt.ControlModifier)
            Keys.onEnterPressed: event => commander.runCurrent(event.modifiers & Qt.ControlModifier)

            Label {
                visible: input.text.length === 0
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Search instances, worlds, servers, mods, settings and actions")
                font.pixelSize: 16
                color: Theme.textDim
            }
        }
        Rectangle {
            y: 62
            width: parent.width
            height: 1
            color: Theme.line
        }

        ListView {
            id: list
            y: 63
            width: parent.width
            height: parent.height - 63 - 40
            clip: true
            model: commander.results
            topMargin: 6
            bottomMargin: 6
            highlightMoveDuration: 0
            boundsBehavior: Flickable.StopAtBounds

            Accessible.role: Accessible.List
            Accessible.name: qsTr("Results")

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row

                required property var modelData
                required property int index

                readonly property bool current: ListView.isCurrentItem
                readonly property bool firstOfSection: index === 0 || commander.results[index - 1].section !== modelData.section

                width: list.width
                height: firstOfSection ? 70 : 44

                Label {
                    visible: row.firstOfSection
                    x: 20
                    y: 8
                    text: row.modelData.section
                    role: "meta"
                    color: Theme.textDim
                }

                Rectangle {
                    x: 8
                    y: row.firstOfSection ? 26 : 0
                    width: parent.width - 16
                    height: 44
                    radius: Theme.radius
                    color: row.current ? Theme.hover : "transparent"

                    Accessible.role: Accessible.ListItem
                    Accessible.name: row.modelData.title
                    Accessible.description: row.modelData.hint
                    Accessible.selected: row.current
                    Accessible.onPressAction: {
                        list.currentIndex = row.index
                        commander.runCurrent(false)
                    }

                    HoverHandler {
                        onPointChanged: if (hovered) list.currentIndex = row.index
                    }
                    TapHandler {
                        onTapped: {
                            list.currentIndex = row.index
                            commander.runCurrent(false)
                        }
                    }

                    Rectangle {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 28
                        height: 28
                        radius: 7
                        color: row.modelData.image !== "" ? Theme.sunken : "transparent"

                        Image {
                            visible: row.modelData.image !== ""
                            anchors.fill: parent
                            anchors.margins: 3
                            source: row.modelData.image
                            sourceSize: Qt.size(48, 48)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                        Icon {
                            visible: row.modelData.image === ""
                            anchors.centerIn: parent
                            name: row.modelData.icon
                            size: 16
                            color: row.current ? Theme.text : Theme.textMuted
                        }
                    }
                    Label {
                        id: titleLabel
                        x: 50
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - 190)
                        text: row.modelData.title
                        role: "strong"
                    }
                    Label {
                        anchors.left: titleLabel.right
                        anchors.leftMargin: 10
                        anchors.right: keysLabel.left
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.hint
                        role: "small"
                        color: Theme.textDim
                    }
                    Label {
                        id: keysLabel
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.current && row.modelData.keys === qsTr("Play") ? qsTr("Enter to play") : row.modelData.keys
                        role: "meta"
                        color: row.current ? Theme.textMuted : Theme.textDim
                    }
                }
            }
        }

        EmptyState {
            visible: commander.results.length === 0
            y: 63
            width: parent.width
            height: parent.height - 63 - 40
            iconName: "search-x"
            title: qsTr("No matches")
            detail: qsTr("Try a different word, or the name of an instance.")
        }

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 40
            width: parent.width
            height: 1
            color: Theme.line
        }
        Row {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 13
            x: 20
            spacing: 18

            Repeater {
                model: [
                    { keys: "Up Down", what: qsTr("Move") },
                    { keys: "Enter", what: qsTr("Run") },
                    { keys: "Ctrl Enter", what: qsTr("Open in its instance") },
                    { keys: "Esc", what: qsTr("Close") }
                ]

                Row {
                    required property var modelData
                    spacing: 6
                    Label {
                        text: modelData.keys
                        role: "meta"
                        color: Theme.textMuted
                    }
                    Label {
                        text: modelData.what
                        role: "caption"
                        color: Theme.textDim
                    }
                }
            }
        }
    }
}
