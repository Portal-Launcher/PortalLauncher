import QtQuick
import Portal
import Portal.Backend
import "../friends"
import "PeopleLinks.js" as PeopleLinks

// Your profile, being written. The picture above shows every letter as it is typed; nothing goes to anybody before Save.
// What was begun stays while the launcher runs, also when the page is left.
FocusScope {
    id: form

    property var page: null
    readonly property var saved: page && page.mine.profile ? page.mine.profile : ({})
    readonly property bool muted: page !== null && page.mine.muted === true
    readonly property bool wide: width >= 860

    // ---- What is typed

    property var draft: fresh()
    // What it was begun from: only what differs from that was changed here, and only that is sent. Everything else is as
    // the account has it, also when the website or another PC changed it since.
    property var was: fresh()
    // What was changed here and somewhere else as well. Said before it is saved over.
    property var clash: []
    readonly property bool dirty: Object.keys(change()).length > 0
    readonly property string warning: clash.length === 0 ? "" : clash.length === 1
        ? qsTr("You also changed %1 somewhere else since. Save puts what is here in its place.").arg(called(clash[0]))
        : qsTr("You also changed %1 parts of this somewhere else since. Save puts what is here in their place.").arg(clash.length)
    readonly property string wrong: {
        const words = PeopleLinks.letters(draft.words.trim()).length
        const lines = draft.words.split("\n").filter(line => line.trim().length > 0).length
        if (lines > 4)
            return qsTr("A description has up to 4 lines. This one has %1.").arg(lines)
        if (words > 300)
            return qsTr("A description has up to 300 letters. This one has %1.").arg(words)
        for (const link of draft.links) {
            const name = link.name.trim()
            if (name.length > 0 && !PeopleLinks.good(link.site, name))
                return PeopleLinks.inAddress(name) ? qsTr("That isn't the address of somebody's page. Paste your own, or type your name there.")
                                                   : qsTr("%1 is not a name on %2.").arg(name).arg(PeopleLinks.sites[link.site].name)
        }
        const twice = tidyLinks(draft.links).find((l, i, all) => all.findIndex(o => o.site === l.site) !== i)
        if (twice)
            return qsTr("%1 is there twice. There is room for one link to each site.").arg(PeopleLinks.sites[twice.site].name)
        return ""
    }

    function fresh() {
        const pins = saved.pins || {}
        return { as: saved.as || "", pronouns: saved.pronouns || "", words: saved.words || "", place: saved.place || "",
                 likes: (saved.likes || []).slice(), links: (saved.links || []).map(l => ({ site: l.site, name: l.name })),
                 pack: pins.pack || "", scene: pins.scene || "", cape: pins.cape || "" }
    }
    function tidyLinks(links) {
        return links.map(l => ({ site: l.site, name: l.name.trim() })).filter(l => l.name.length > 0)
    }
    function called(key) {
        return key === "as" ? qsTr("the name you go by") : key === "pronouns" ? qsTr("your pronouns") : key === "words" ? qsTr("your description")
             : key === "place" ? qsTr("your location") : key === "likes" ? qsTr("what you like to do") : key === "links" ? qsTr("your links")
             : key === "pack" || key === "scene" ? qsTr("the picture behind you") : qsTr("your cape")
    }
    // The account has something newer: what was typed here goes on top of it.
    function meet() {
        if (page.finishing || page.mine.saving === true || page.mine.state !== "ready")
            return
        const same = (a, b) => JSON.stringify(a) === JSON.stringify(b)
        const is = fresh()
        if (same(is, was))
            return
        const next = Object.assign({}, is)
        const both = clash.filter(key => !same(draft[key], is[key]))
        for (const key of Object.keys(was)) {
            if (same(draft[key], was[key]))
                continue
            next[key] = draft[key]
            if (!same(was[key], is[key]) && !same(draft[key], is[key]) && both.indexOf(key) < 0)
                both.push(key)
        }
        was = is
        draft = next
        clash = both
        keep()
    }
    function keep() {
        PeopleLinks.keepDraft(People.myId, dirty ? { draft: draft, was: was, clash: clash } : null)
    }
    // Only what was changed here.
    function change() {
        const out = {}
        for (const key of ["as", "pronouns", "place"]) {
            const now = draft[key].replace(/\s+/g, " ").trim()
            if (now !== was[key])
                out[key] = now
        }
        const words = draft.words.replace(/[ \t]+/g, " ").replace(/\n{3,}/g, "\n\n").trim()
        if (words !== was.words)
            out.words = words
        if (JSON.stringify(draft.likes) !== JSON.stringify(was.likes))
            out.likes = draft.likes
        const links = tidyLinks(draft.links)
        if (JSON.stringify(links) !== JSON.stringify(was.links))
            out.links = links
        if (draft.pack !== was.pack || draft.cape !== was.cape || draft.scene !== was.scene)
            out.pins = Object.assign({}, draft.pack !== was.pack ? { pack: draft.pack } : {}, draft.scene !== was.scene ? { scene: draft.scene } : {}, draft.cape !== was.cape ? { cape: draft.cape } : {})
        return out
    }
    function set(key, value) {
        if (draft[key] === value)
            return
        draft = Object.assign({}, draft, { [key]: value })
        keep()
    }
    function toggleLike(key) {
        const has = draft.likes.indexOf(key) >= 0
        if (has)
            set("likes", draft.likes.filter(l => l !== key))
        else if (draft.likes.length < 4)
            set("likes", draft.likes.concat([key]))
    }
    function setLink(at, site, name) {
        const links = draft.links.map(l => ({ site: l.site, name: l.name }))
        links[at] = { site: site, name: name }
        set("links", links)
    }
    function addLink() {
        const used = draft.links.map(l => l.site)
        const next = Object.keys(PeopleLinks.sites).find(site => used.indexOf(site) < 0) || "youtube"
        set("links", draft.links.concat([{ site: next, name: "" }]))
        Qt.callLater(() => { const row = linkRows.itemAt(linkRows.count - 1); if (row) row.take() })
    }
    function dropLink(at) {
        set("links", draft.links.filter((l, i) => i !== at))
    }

    function take() {
        goesBy.forceActiveFocus(Qt.TabFocusReason)
    }
    // Not kept any more: Cancel, or saved.
    function forget() {
        PeopleLinks.keepDraft(People.myId, null)
    }
    Component.onCompleted: {
        // From here on they change only when somebody types or meet() says so.
        const kept = PeopleLinks.draft(People.myId)
        was = kept ? kept.was : fresh()
        draft = kept ? kept.draft : fresh()
        clash = kept ? kept.clash : []
        meet()
        People.loadMine()
    }
    Connections {
        target: People
        function onMineChanged() { Qt.callLater(form.meet) }
    }
    // Back from the browser, where the same profile can be edited.
    Connections {
        target: Qt.application
        function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive && !form.page.finishing) People.loadMine() }
    }

    implicitHeight: column.height

    component Field: TextField {
        implicitHeight: 40
        font.pixelSize: 14
        leftPadding: 13
        enabled: !form.muted
    }
    component Part: Item {
        id: part
        property string title
        property string note: ""
        property bool first: false
        property bool here: true
        default property alias body: inner.data

        width: parent ? parent.width : 0
        visible: here
        height: !here ? 0 : (form.wide ? Math.max(heads.height, inner.height) : heads.height + 14 + inner.height) + (first ? 0 : 28) + 28

        Accessible.role: Accessible.Grouping
        Accessible.name: title

        Rectangle {
            visible: !part.first
            width: parent.width
            height: 1
            color: Theme.line
        }
        Column {
            id: heads
            y: part.first ? 0 : 28
            width: form.wide ? 250 : parent.width
            spacing: 4
            Label { width: parent.width; text: part.title; role: "heading"; font.pixelSize: 17 }
            Label {
                visible: text.length > 0
                width: parent.width
                text: part.note
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
        }
        Column {
            id: inner
            x: form.wide ? 290 : 0
            y: form.wide ? heads.y : heads.y + heads.height + 14
            width: Math.min(640, parent.width - x)
            spacing: 18
        }
    }
    component Named: Column {
        id: named
        property string label
        default property alias field: holder.data
        spacing: 7
        Label { text: named.label; role: "strong" }
        Item {
            id: holder
            width: parent.width
            height: childrenRect.height
        }
    }

    Column {
        id: column
        width: parent.width

        ProfileNotice {
            visible: form.muted
            tone: "warning"
            iconName: "circle-alert"
            title: qsTr("You can't change what you wrote right now")
            detail: qsTr("Somebody at Portal took it off your profile. What you like, your picture and your cape can still be changed.")
        }
        Item { width: 1; height: 24; visible: form.muted }

        Part {
            first: true
            title: qsTr("About you")
            note: qsTr("Your Minecraft name always stands above it.")

            Flow {
                width: parent.width
                spacing: 16

                Named {
                    label: qsTr("Name you go by")
                    width: parent.width >= 440 ? Math.round((parent.width - 16) * 0.6) : parent.width
                    Field {
                        id: goesBy
                        objectName: "editAs"
                        width: parent.width
                        focus: true
                        maximumLength: 24
                        text: form.draft.as
                        Accessible.name: qsTr("Name you go by")
                        onTextEdited: form.set("as", text)
                    }
                }
                Named {
                    label: qsTr("Pronouns")
                    width: parent.width >= 440 ? parent.width - 16 - Math.round((parent.width - 16) * 0.6) : parent.width
                    Field {
                        objectName: "editPronouns"
                        width: parent.width
                        maximumLength: 20
                        text: form.draft.pronouns
                        Accessible.name: qsTr("Pronouns")
                        onTextEdited: form.set("pronouns", text)
                    }
                }
            }
            Named {
                label: qsTr("Description")
                width: parent.width
                ShareTextArea {
                    id: words
                    objectName: "editWords"
                    width: parent.width
                    height: Math.max(104, implicitHeight)
                    leftPadding: 13
                    font.pixelSize: 14
                    enabled: !form.muted
                    Accessible.name: qsTr("Description")
                    Component.onCompleted: text = form.draft.words
                    readonly property string outside: form.draft.words
                    onOutsideChanged: if (outside !== text) text = outside
                    onTextChanged: {
                        // Too long is said below and not cut off; only a whole book is.
                        const kept = text.slice(0, 2000)
                        if (kept !== text) {
                            const at = cursorPosition
                            text = kept
                            cursorPosition = Math.min(at, kept.length)
                            return
                        }
                        form.set("words", kept)
                    }
                }
                Label {
                    y: words.height + 6
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    readonly property int letters: PeopleLinks.letters(form.draft.words.trim()).length
                    readonly property int lines: form.draft.words.split("\n").filter(line => line.trim().length > 0).length
                    text: lines > 4 ? qsTr("%1 of 4 lines").arg(lines) : qsTr("%1 of 300").arg(letters)
                    role: "small"
                    tabular: true
                    color: lines > 4 || letters > 300 ? Theme.danger : Theme.textDim
                }
            }
            Named {
                label: qsTr("Location")
                width: parent.width
                Field {
                    objectName: "editPlace"
                    width: parent.width
                    maximumLength: 40
                    text: form.draft.place
                    Accessible.name: qsTr("Location")
                    onTextEdited: form.set("place", text)
                }
            }
        }

        Part {
            title: qsTr("What you like to do")
            note: qsTr("Pick up to 4.")

            Flow {
                width: parent.width
                spacing: 8

                Repeater {
                    model: PeopleLinks.likes

                    Button {
                        required property var modelData
                        readonly property bool on: form.draft.likes.indexOf(modelData.key) >= 0
                        objectName: "editLike-" + modelData.key
                        variant: on ? "primary" : "secondary"
                        enabled: on || form.draft.likes.length < 4
                        text: PeopleLinks.likeName(modelData.key)
                        Accessible.checkable: true
                        Accessible.checked: on
                        onClicked: form.toggleLike(modelData.key)
                    }
                }
            }
        }

        Part {
            title: qsTr("Links")
            note: qsTr("Where else people find you. You can paste the address of your page.")

            Column {
                width: parent.width
                spacing: 10

                Repeater {
                    id: linkRows
                    model: form.draft.links.length

                    Row {
                        id: linkRow
                        required property int index
                        readonly property var link: form.draft.links[index] || ({ site: "youtube", name: "" })
                        readonly property bool bad: link.name.trim().length > 0 && !PeopleLinks.good(link.site, link.name.trim())
                        width: parent.width
                        spacing: 8
                        function take() { linkName.forceActiveFocus(Qt.TabFocusReason) }

                        Select {
                            objectName: "editLinkSite-" + linkRow.index
                            width: 170
                            implicitHeight: 40
                            enabled: !form.muted
                            model: PeopleLinks.siteOptions
                            textRole: "label"
                            currentIndex: PeopleLinks.siteOptions.findIndex(o => o.value === linkRow.link.site)
                            Accessible.name: qsTr("Site")
                            onActivated: at => {
                                form.setLink(linkRow.index, PeopleLinks.siteOptions[at].value, linkRow.link.name)
                                currentIndex = Qt.binding(() => PeopleLinks.siteOptions.findIndex(o => o.value === linkRow.link.site))
                            }
                        }
                        Field {
                            id: linkName
                            objectName: "editLinkName-" + linkRow.index
                            width: parent.width - 170 - 40 - 16
                            maximumLength: 200
                            text: linkRow.link.name
                            invalid: linkRow.bad && !activeFocus
                            placeholderText: qsTr("Your name there")
                            onTextEdited: {
                                const found = PeopleLinks.inAddress(text)
                                form.setLink(linkRow.index, found && found.site ? found.site : linkRow.link.site, found && found.site ? found.name : text)
                                text = Qt.binding(() => linkRow.link.name)
                            }
                        }
                        IconButton {
                            objectName: "editLinkDrop-" + linkRow.index
                            anchors.verticalCenter: parent.verticalCenter
                            iconName: "x"
                            tip: qsTr("Take it off")
                            onClicked: form.dropLink(linkRow.index)
                        }
                    }
                }
                Button {
                    objectName: "editLinkAdd"
                    visible: form.draft.links.length < 6
                    enabled: !form.muted
                    iconName: "plus"
                    text: qsTr("Add a link")
                    onClicked: form.addLink()
                }
            }
        }

        Part {
            title: qsTr("The picture behind you")
            note: form.page.packs.length > 0 ? qsTr("A pack you play most, or one of Portal's own places.") : qsTr("One of Portal's own places. Packs you play join them.")

            Grid {
                id: pictures
                width: parent.width
                columns: width < 520 ? 2 : 4
                spacing: 12

                Repeater {
                    model: form.page.packs.slice(0, 4).concat(Scenes.names.map(name => ({ scene: name })))

                    Item {
                        id: choice
                        required property var modelData
                        required property int index
                        readonly property string scene: modelData.scene || ""
                        readonly property var about: scene.length === 0 && People.revision >= 0 ? People.pack(modelData.key) : ({})
                        readonly property bool on: scene.length > 0 ? form.draft.scene === scene : form.draft.scene.length > 0 ? false : form.draft.pack.length > 0 ? form.draft.pack === modelData.key : index === 0
                        objectName: "editPicture-" + index
                        width: Math.floor((pictures.width - (pictures.columns - 1) * 12) / pictures.columns)
                        height: Math.round(width * 0.56) + (scene.length > 0 ? 0 : 26)
                        activeFocusOnTab: true

                        function pick() {
                            form.set("scene", scene)
                            if (scene.length === 0)
                                form.set("pack", modelData.key)
                        }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: scene.length > 0 ? qsTr("Place %1").arg(index - Math.min(4, form.page.packs.length) + 1) : pictureName.text
                        Accessible.checked: on
                        Accessible.onPressAction: pick()
                        Keys.onReturnPressed: pick()
                        Keys.onEnterPressed: pick()
                        Keys.onSpacePressed: pick()

                        Cover {
                            id: small
                            width: parent.width
                            height: parent.height - (choice.scene.length > 0 ? 0 : 26)
                            radius: Theme.radius
                            decodeSize: Qt.size(480, 270)
                            source: choice.scene.length > 0 ? Scenes.picture(Scenes.names.indexOf(choice.scene)) : String(choice.about.picture || "").length > 0 ? choice.about.picture : Scenes.picture(Scenes.suited(choice.modelData.key, choice.about.title || ""))
                        }
                        Rectangle {
                            anchors.fill: small
                            anchors.margins: choice.on ? -2 : 0
                            radius: Theme.radius + (choice.on ? 2 : 0)
                            color: "transparent"
                            border.width: choice.on ? 3 : 1
                            border.color: choice.on ? Theme.accent : pictureOver.hovered ? Theme.onArtLineStrong : Theme.onArtRim
                            FocusRing { visible: choice.activeFocus }
                        }
                        Label {
                            id: pictureName
                            y: small.height + 7
                            width: parent.width
                            visible: choice.scene.length === 0
                            text: choice.about.title || qsTr("A pack")
                            role: "small"
                            color: choice.on ? Theme.text : Theme.textMuted
                        }
                        HoverHandler { id: pictureOver; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: choice.pick() }
                    }
                }
            }
        }

        Part {
            here: form.page.capes.length > 0
            title: qsTr("The cape you wear here")
            note: qsTr("Pick one to always wear it on your profile, or none to wear what is on your account.")

            Flow {
                id: capeRow
                width: parent.width
                spacing: 8

                Repeater {
                    model: form.page.capes

                    ProfileCape {
                        required property var modelData
                        objectName: "editCape-" + modelData.hash
                        hash: modelData.hash
                        name: modelData.name || qsTr("A cape")
                        on: form.draft.cape === modelData.hash
                        onPicked: form.set("cape", on ? "" : modelData.hash)
                    }
                }
            }
        }

        Part {
            here: form.page.names.length > 0
            title: qsTr("Names you had")
            note: qsTr("One you take out is gone for good, at once.")

            Column {
                id: oldNames
                width: parent.width

                Repeater {
                    model: form.page.names

                    Item {
                        id: oldName
                        required property var modelData
                        required property int index
                        width: oldNames.width
                        height: 42

                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: oldName.modelData.name
                            role: "strong"
                        }
                        Button {
                            objectName: "editForget-" + oldName.index
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            size: "sm"
                            variant: "ghost"
                            text: qsTr("Take it out")
                            Accessible.name: qsTr("Take out %1").arg(oldName.modelData.name)
                            onClicked: People.change({ forgetName: oldName.modelData.name })
                        }
                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: 1
                            color: Theme.line
                        }
                    }
                }
            }
        }
    }
}
