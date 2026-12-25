import QtQuick
import Portal
import Portal.Backend
import "../friends"
import "PeopleLinks.js" as PeopleLinks
import "PeopleWords.js" as PeopleWords

// Your profile, being written. The page stays as everybody sees it: the lines are written where they stand, on the
// picture (ProfileBanner), and what is picked instead of typed is picked here, right under it. Nothing goes to anybody
// before Save. What was begun stays while the launcher runs, also when the page is left.
FocusScope {
    id: form

    property var page: null
    readonly property var saved: page && page.mine.profile ? page.mine.profile : ({})
    readonly property bool muted: page !== null && page.mine.muted === true

    // ---- What is typed

    // Nothing is written or picked while a save is on its way: it would be lost with the answer.
    readonly property bool locked: muted || page !== null && page.finishing
    property var draft: fresh()
    // What it was begun from: only what differs from that was changed here, and only that is sent. Everything else is as
    // the account has it, also when the website or another PC changed it since.
    property var was: fresh()
    // What was changed here and somewhere else as well. Said before it is saved over.
    property var clash: []
    readonly property bool dirty: Object.keys(change()).length > 0
    readonly property string warning: clash.length === 0 ? "" : clash.length === 1
        ? qsTr("You also changed %1 somewhere else. Saving here replaces that change.").arg(called(clash[0]))
        : qsTr("You also changed %1 parts of your profile somewhere else. Saving here replaces those changes.").arg(clash.length)
    readonly property string wrong: {
        const words = PeopleLinks.letters(draft.words.trim()).length
        const lines = draft.words.split("\n").filter(line => line.trim().length > 0).length
        if (lines > 4)
            return qsTr("A description has up to 4 lines. This one has %1.").arg(lines)
        if (words > 300)
            return qsTr("A description has up to 300 letters. This one has %1.").arg(words)
        return ""
    }

    function fresh() {
        const pins = saved.pins || {}
        return { as: saved.as || "", pronouns: saved.pronouns || "", words: saved.words || "", place: saved.place || "",
                 links: (saved.links || []).map(l => l.site),
                 pack: pins.pack || "", scene: pins.scene || "", cape: pins.cape || "", shadow: pins.shadow !== false }
    }
    function called(key) {
        return key === "as" ? qsTr("your nickname") : key === "pronouns" ? qsTr("your pronouns") : key === "words" ? qsTr("your description")
             : key === "place" ? qsTr("your location") : key === "links" ? qsTr("your links")
             : key === "pack" || key === "scene" || key === "shadow" ? qsTr("your background") : qsTr("your cape")
    }
    // The account has something newer: what was typed here goes on top of it.
    function meet() {
        if (page.finishing || page.mine.saving === true || page.mine.state !== "ready")
            return
        const same = (a, b) => JSON.stringify(a) === JSON.stringify(b)
        const is = fresh()
        // One that was turned on here and disconnected before Save is nobody's to show.
        const there = draft.links.filter(site => (page.mine.connections || []).some(c => c.site === site))
        if (there.length < draft.links.length)
            set("links", there)
        if (same(is, was))
            return
        const next = Object.assign({}, is)
        // An account that was connected or taken off meanwhile changes nothing you chose: a new one comes on at the end.
        const links = draft.links.filter(site => is.links.indexOf(site) >= 0 || was.links.indexOf(site) < 0)
                           .concat(is.links.filter(site => was.links.indexOf(site) < 0 && draft.links.indexOf(site) < 0))
        const both = clash.filter(key => !same(draft[key], is[key]))
        for (const key of Object.keys(was)) {
            if (same(draft[key], was[key]))
                continue
            if (key === "links") {
                next.links = links
                continue
            }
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
        if (JSON.stringify(draft.links) !== JSON.stringify(was.links))
            out.links = draft.links
        if (draft.pack !== was.pack || draft.cape !== was.cape || draft.scene !== was.scene || draft.shadow !== was.shadow)
            out.pins = Object.assign({}, draft.pack !== was.pack ? { pack: draft.pack } : {}, draft.scene !== was.scene ? { scene: draft.scene } : {}, draft.cape !== was.cape ? { cape: draft.cape } : {}, draft.shadow !== was.shadow ? { shadow: draft.shadow } : {})
        return out
    }
    function set(key, value) {
        if (draft[key] === value)
            return
        draft = Object.assign({}, draft, { [key]: value })
        keep()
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

    implicitHeight: column.height + 36

    // ---- What is picked

    property string tab: "background"
    readonly property var tabs: {
        const out = [{ key: "background", label: qsTr("Background") }]
        if (page.capes.length > 0)
            out.push({ key: "cape", label: qsTr("Cape") })
        out.push({ key: "links", label: qsTr("Links") })
        if (page.names.length > 0)
            out.push({ key: "names", label: qsTr("Previous names") })
        return out
    }
    // The names are gone when somebody else signs in: so is their place.
    onTabsChanged: if (!tabs.some(t => t.key === tab)) tab = "background"

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.surface
        border.width: 1
        border.color: Theme.line
    }

    Column {
        id: column
        x: 20
        y: 14
        width: parent.width - 40
        spacing: 16

        ProfileNotice {
            visible: form.muted
            tone: "warning"
            iconName: "circle-alert"
            title: qsTr("You can't change what you wrote right now")
            detail: qsTr("Portal staff removed it from your profile. You can still change your background and your cape.")
        }
        Tabs {
            objectName: "editTabs"
            width: parent.width
            tabs: form.tabs
            current: form.tab
            onPicked: key => form.tab = key
        }
        Label {
            width: parent.width
            text: form.tab === "background" ? (form.page.packs.length > 0 ? qsTr("Artwork from a pack you play, or one of Portal's scenes.") : qsTr("One of Portal's scenes. Packs you play also show up here."))
                : form.tab === "cape" ? qsTr("Pick a cape to show on your profile, or none to show the one you're wearing.")
                : form.tab === "links" ? qsTr("Accounts you signed in to, so people know they're yours.")
                : qsTr("Everyone can see your previous names, except the ones you hide.")
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
        // The shadow over the left of the background. Others see it the way you choose.
        Row {
            visible: form.tab === "background"
            spacing: 10

            Switch {
                id: shadowOn
                objectName: "editShadow"
                anchors.verticalCenter: parent.verticalCenter
                checked: form.draft.shadow
                Accessible.name: shadowWord.text
                onToggled: {
                    form.set("shadow", checked)
                    checked = Qt.binding(() => form.draft.shadow)
                }
            }
            Label {
                id: shadowWord
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Background shadow")
                TapHandler { onTapped: form.set("shadow", !form.draft.shadow) }
            }
        }
        Loader {
            active: form.tab === "background"
            visible: active
            width: parent.width
            sourceComponent: Component {
                Grid {
                    id: pictures
                    width: parent.width
                    columns: Math.max(3, Math.floor((width + 10) / 132))
                    spacing: 10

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
                            width: Math.floor((pictures.width - (pictures.columns - 1) * 10) / pictures.columns)
                            readonly property string title: scene.length > 0 ? Scenes.title(scene) : about.title || qsTr("A pack")
                            height: Math.round(width * 0.56)
                            activeFocusOnTab: true

                            function pick() {
                                form.set("scene", scene)
                                if (scene.length === 0)
                                    form.set("pack", modelData.key)
                            }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: title
                            Accessible.checked: on
                            Accessible.onPressAction: pick()
                            Keys.onReturnPressed: pick()
                            Keys.onEnterPressed: pick()
                            Keys.onSpacePressed: pick()

                            Cover {
                                id: small
                                width: parent.width
                                height: parent.height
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
                            Tip { text: choice.title; shown: pictureOver.hovered || choice.activeFocus }
                            HoverHandler { id: pictureOver; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: choice.pick() }
                        }
                    }
                }
            }
        }
        Loader {
            active: form.tab === "cape"
            visible: active
            width: parent.width
            sourceComponent: Component {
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
                            said: modelData.name || ""
                            on: form.draft.cape === modelData.hash
                            onPicked: form.set("cape", on ? "" : modelData.hash)
                        }
                    }
                }
            }
        }
        Loader {
            active: form.tab === "links"
            visible: active
            width: parent.width
            sourceComponent: Component {
                Item {
                    implicitHeight: sites.height
                    ProfileAccounts {
                        id: sites
                        objectName: "editAccounts"
                        width: Math.min(640, parent.width)
                        shown: form.draft.links
                        onChosen: sites => form.set("links", sites)
                    }
                }
            }
        }
        Loader {
            active: form.tab === "names"
            visible: active
            width: parent.width
            sourceComponent: Component {
                Item {
                    implicitHeight: oldNames.height
                    Column {
                        id: oldNames
                        width: Math.min(640, parent.width)

                        Repeater {
                            model: form.page.names.slice().sort((a, b) => (b.until || 0) - (a.until || 0))    // the newest first, as on the page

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
                                    opacity: oldName.modelData.off ? 0.55 : 1
                                }
                                Label {
                                    anchors.right: hideName.left
                                    anchors.rightMargin: 14
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: oldName.modelData.off ? qsTr("Hidden") : oldName.modelData.since > 0 ? PeopleWords.day(oldName.modelData.since) : ""
                                    color: Theme.textMuted
                                }
                                Button {
                                    id: hideName
                                    objectName: "editName-" + oldName.index
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    size: "sm"
                                    variant: "ghost"
                                    iconName: oldName.modelData.off ? "eye" : "eye-off"
                                    text: oldName.modelData.off ? qsTr("Show") : qsTr("Hide")
                                    Accessible.name: (oldName.modelData.off ? qsTr("Show %1") : qsTr("Hide %1")).arg(oldName.modelData.name)
                                    onClicked: People.change(oldName.modelData.off ? { showName: oldName.modelData.name } : { hideName: oldName.modelData.name })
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
    }
}
