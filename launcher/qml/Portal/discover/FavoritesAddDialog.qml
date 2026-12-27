import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "store/StoreCovers.js" as Covers

// Adding favorites to an instance in one go. Says first what will happen: how many
// fit, which do not and why, what is there already. Then one job in the install
// queue does it, with what they need coming along the way a single install does.
Dialog {
    id: dialog

    property string instanceId: ""
    property string listId: ""
    // Projects that need not be favorites, and what they are called together: a collection from Discover's front page.
    property var hits: null
    property string named: ""
    // What a collection says about itself: { game, loader, oneOf, newWorld }.
    property var about: ({})
    property var plan: ({})
    // Rows the player unticked, by key, and whether it was the player: until then they are what suits the plan.
    property var unticked: ({})
    property bool touched: false
    // Data packs go into one world, by its folder. "" is the one played last, until one was chosen. What changes the
    // land for good goes into none that was not (`plan.choose`).
    property string world: ""
    property bool worldChosen: false
    property bool withIris: true
    readonly property bool iris: hits !== null && plan.iris === true && withIris

    // Best first. Which one that is may only be known once the folders have been read, so until somebody chooses it is asked again.
    property var instances: []
    property bool settled: false
    readonly property var chosen: instances.find(i => i.id === instanceId) || null
    readonly property var adding: (plan.add || []).filter(r => unticked[r.key] !== true)
    readonly property int fitting: (plan.add || []).length
    readonly property string where: plan.instanceName || ""
    // Why none of these fit, when it is the same for all of them: said once instead of behind each.
    readonly property string misfit: {
        const rows = plan.wontFit || []
        if (rows.length < 2 || rows.some(r => r.reason !== rows[0].reason || r.detail !== rows[0].detail))
            return ""
        return rows[0].detail !== "" ? qsTr("%1. %2").arg(rows[0].reason).arg(rows[0].detail) : rows[0].reason
    }
    readonly property bool noneFits: fitting === 0 && misfit !== "" && (plan.wontFit || []).length === plan.total

    signal makeRequested()

    // For a collection the instances it suits come first.
    function offered() {
        return hits ? Favorites.instancesFor(hits, about.game || "", about.loader || "") : Favorites.instances()
    }

    objectName: "favoritesAddDialog"
    title: hits ? qsTr("Add to an instance") : qsTr("Add favorites to an instance")
    subtitle: hits ? named : ""
    width: Math.min(640, parent ? parent.width - 48 : 640)

    function openWith(projects, name, id, collection) {
        hits = projects
        named = name
        about = collection || {}
        start(id, "")
    }
    function openFor(id, list) {
        hits = null
        about = {}
        start(id, list)
    }
    function start(id, list) {
        instances = offered()
        settled = id !== ""
        instanceId = id !== "" ? id : (instances[0] || { id: "" }).id
        listId = list || ""
        world = ""
        worldChosen = false
        withIris = true
        begin()
        open()
    }

    function begin() {
        touched = false
        refresh()
    }
    function refresh() {
        plan = instanceId === "" ? ({}) : hits ? Favorites.planOf(instanceId, hits, world, worldChosen, about.newWorld === true) : Favorites.plan(instanceId, listId, world, worldChosen)
        if (touched)
            return
        const keep = Covers.wanted(plan.add || [], hits || [], about.oneOf || 0)
        const out = {}
        for (const row of plan.add || []) {
            if (keep.indexOf(row.key) < 0)
                out[row.key] = true
        }
        unticked = out
    }

    function reread() {
        if (!settled && !touched) {
            instances = offered()
            const best = (instances[0] || { id: "" }).id
            // The plan for another one is made as it changes.
            if (best !== instanceId) {
                instanceId = best
                return
            }
        }
        refresh()
    }

    function setTicked(key, on) {
        const next = Object.assign({}, unticked)
        if (on)
            delete next[key]
        else
            next[key] = true
        touched = true
        unticked = next
    }

    function go() {
        const keys = adding.map(r => r.key)
        if (keys.length === 0 || plan.choose === true)
            return
        if (hits)
            Favorites.addHits(instanceId, hits, keys, named, plan.world || "", iris, about.newWorld === true)
        else
            Favorites.addToInstance(instanceId, keys, listId, plan.world || "")
        close()
    }

    onInstanceIdChanged: if (visible) { world = ""; worldChosen = false; begin() }
    onListIdChanged: if (visible) begin()

    // What the instance has arrives a moment after the dialog opens the first time.
    Connections {
        target: Discover
        enabled: dialog.visible
        function onRevisionChanged() { dialog.reread() }
    }
    Connections {
        target: Favorites
        enabled: dialog.visible
        function onChanged() { dialog.reread() }
    }

    component Section: Label {
        width: parent ? parent.width : 0
        topPadding: 6
        role: "group"
        color: Theme.textMuted
    }

    Row {
        width: parent.width
        spacing: 10

        Select {
            objectName: "favoritesAddInstance"
            width: dialog.hits ? parent.width - (make.visible ? make.width + 10 : 0) : Math.round((parent.width - 10) * 0.6)
            searchable: true
            // Two of the same name are told apart by what they run on.
            model: dialog.instances.map(i => qsTr("%1 (%2)").arg(i.name).arg(i.loader + " " + i.mcVersion))
            currentIndex: dialog.instances.findIndex(i => i.id === dialog.instanceId)
            onActivated: index => {
                dialog.settled = true
                dialog.instanceId = dialog.instances[index].id
            }
            Accessible.name: qsTr("Instance")
        }
        Button {
            id: make
            objectName: "favoritesAddMake"
            // A data pack goes into a world, and a new instance has none yet.
            visible: dialog.hits !== null && dialog.hits.some(h => h.type !== "datapack")
            iconName: "plus"
            text: qsTr("Make an instance")
            tip: qsTr("With all of these in it")
            onClicked: {
                dialog.close()
                dialog.makeRequested()
            }
        }
        Select {
            objectName: "favoritesAddList"
            visible: !dialog.hits
            width: parent.width - 10 - Math.round((parent.width - 10) * 0.6)
            model: [{ id: "", name: qsTr("All favorites") }].concat(Favorites.lists)
            textRole: "name"
            currentIndex: Math.max(0, Favorites.lists.findIndex(l => l.id === dialog.listId) + 1)
            onActivated: index => dialog.listId = index === 0 ? "" : Favorites.lists[index - 1].id
            Accessible.name: qsTr("Which favorites")
        }
    }

    // Mods picked for one version and loader, and this is another. Of anything else each says for itself whether it fits.
    Label {
        objectName: "favoritesAddMismatch"
        readonly property bool mods: dialog.hits !== null && dialog.hits.filter(h => h.type === "mod").length * 2 > dialog.hits.length
        visible: mods && (dialog.about.loader || "") !== "" && dialog.chosen !== null && dialog.chosen.exact === false && (dialog.plan.wontFit || []).length > 0
        width: parent.width
        wrapMode: Text.WordWrap
        text: visible ? qsTr("Picked for %1 %2. What doesn't fit %3 is left out.").arg(Discover.loaderLabel(dialog.about.loader || "")).arg(dialog.about.game).arg(dialog.chosen.name) : ""
        role: "small"
        color: Theme.warning
    }
    Row {
        visible: (dialog.plan.worlds || []).length > 0
        width: parent.width
        spacing: 12

        Label {
            id: worldSaid
            height: Theme.controlHeight
            verticalAlignment: Text.AlignVCenter
            text: qsTr("World")
            color: Theme.textMuted
        }
        Select {
            objectName: "favoritesAddWorld"
            width: parent.width - worldSaid.width - 12
            searchable: count > 8
            model: (dialog.plan.worlds || []).map(w => w.name)
            currentIndex: dialog.plan.choose === true ? -1 : (dialog.plan.worlds || []).findIndex(w => w.folder === dialog.plan.world)
            displayText: currentIndex < 0 ? qsTr("Choose a world") : currentText
            onActivated: index => {
                dialog.world = dialog.plan.worlds[index].folder
                dialog.worldChosen = true
                dialog.begin()
            }
            Accessible.name: qsTr("World")
        }
    }

    Label {
        objectName: "favoritesAddLasting"
        visible: dialog.plan.lasting === true
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("This changes the world for good, so a new world is best. Portal makes a backup first.")
        role: "small"
        color: Theme.warning
    }

    // The whole of it in one sentence, before any list.
    Label {
        objectName: "favoritesAddSummary"
        width: parent.width
        wrapMode: Text.WordWrap
        role: "strong"
        text: {
            const p = dialog.plan
            if (dialog.instanceId === "")
                return qsTr("You have no instances yet.")
            if (!p.total)
                return dialog.listId !== "" ? qsTr("Nothing in this list yet.") : qsTr("Nothing in Favorites yet.")
            if (p.there.length === p.total)
                return qsTr("All of them are already there.")
            if (dialog.noneFits)
                return dialog.misfit
            const parts = []
            if (dialog.fitting > 0)
                parts.push(qsTr("%Ln to add", "", dialog.adding.length))
            if (p.there.length > 0)
                parts.push(qsTr("%Ln are already there", "", p.there.length))
            if (p.wontFit.length > 0)
                parts.push(qsTr("%Ln don't fit", "", p.wontFit.length))
            if (p.gone.length > 0)
                parts.push(qsTr("%Ln are no longer listed", "", p.gone.length))
            if (p.packs.length > 0)
                parts.push(qsTr("%Ln are modpacks", "", p.packs.length))
            return parts.join(", ") + "."
        }
    }
    Row {
        visible: dialog.plan.ready === false
        spacing: 8
        Spinner {
            size: 14
            running: parent.visible
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Reading what %1 has").arg(dialog.where)
            role: "small"
            color: Theme.textMuted
        }
    }
    Label {
        visible: dialog.plan.running === true
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("%1 is running. New files load the next time it starts.").arg(dialog.where)
        role: "small"
        color: Theme.warning
    }

    Section {
        visible: dialog.fitting > 0
        text: dialog.about.single === true && dialog.fitting > 1 ? qsTr("One is enough. Tick more to try them.") : qsTr("Will be added, with anything they need")
    }
    // Nothing in there shows a shader yet.
    CheckBox {
        objectName: "favoritesAddIris"
        visible: dialog.hits !== null && dialog.plan.iris === true
        width: parent.width
        text: qsTr("Iris, the mod that loads shaders")
        checked: dialog.withIris
        onClicked: dialog.withIris = checked
    }
    ListView {
        id: addList
        objectName: "favoritesAddRows"
        visible: dialog.fitting > 0
        width: parent.width
        height: Math.min(count * 32, 32 * 8)
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        model: dialog.plan.add || []
        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            required property var modelData
            width: addList.width
            height: 32

            CheckBox {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - note.width - 12
                text: modelData.title
                checked: dialog.unticked[modelData.key] !== true
                onClicked: dialog.setTicked(modelData.key, checked)
            }
            Label {
                id: note
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                visible: text !== ""
                text: dialog.iris && modelData.type === "shader" ? "" : modelData.note
                role: "caption"
                color: Theme.textDim
            }
        }
    }

    Section {
        visible: (dialog.plan.wontFit || []).length > 0 && !dialog.noneFits
        text: qsTr("Don't fit")
    }
    Label {
        visible: dialog.misfit !== "" && !dialog.noneFits
        width: parent.width
        wrapMode: Text.WordWrap
        text: dialog.misfit
        role: "small"
        color: Theme.textDim
    }
    ListView {
        id: misfits
        visible: count > 0 && !dialog.noneFits
        width: parent.width
        height: Math.min(count * 26, 26 * 6)
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        model: dialog.plan.wontFit || []
        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            required property var modelData
            width: misfits.width
            height: 26

            Label {
                id: misfitName
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width * (dialog.misfit !== "" ? 1 : 0.5))
                text: modelData.title
                color: Theme.textMuted
            }
            Label {
                visible: dialog.misfit === ""
                anchors.left: misfitName.right
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                text: modelData.detail !== "" ? qsTr("%1. %2").arg(modelData.reason).arg(modelData.detail) : modelData.reason
                role: "small"
                color: Theme.textDim
            }
        }
    }

    Section {
        visible: (dialog.plan.there || []).length > 0
        text: qsTr("Already installed")
    }
    Label {
        visible: (dialog.plan.there || []).length > 0
        width: parent.width
        wrapMode: Text.WordWrap
        maximumLineCount: 4
        text: (dialog.plan.there || []).map(r => r.title).join(", ") + (dialog.plan.updates > 0 ? "  " + qsTr("(%Ln have an update. Use Update all on the instance to get them.)", "", dialog.plan.updates) : "")
        role: "small"
        color: Theme.textMuted
    }

    Section {
        visible: (dialog.plan.gone || []).length > 0 || (dialog.plan.packs || []).length > 0
        text: qsTr("Left out")
    }
    Label {
        visible: (dialog.plan.gone || []).length > 0
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("No longer listed on their sites: %1").arg((dialog.plan.gone || []).map(r => r.title).join(", "))
        role: "small"
        color: Theme.textMuted
    }
    Label {
        visible: (dialog.plan.packs || []).length > 0
        width: parent.width
        wrapMode: Text.WordWrap
        text: qsTr("Modpacks install as their own instance: %1").arg((dialog.plan.packs || []).map(r => r.title).join(", "))
        role: "small"
        color: Theme.textMuted
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            variant: "ghost"
            onClicked: dialog.close()
        },
        Button {
            objectName: "favoritesAddGo"
            variant: "primary"
            iconName: "plus"
            enabled: dialog.adding.length > 0 && dialog.plan.choose !== true
            width: Math.min(implicitWidth, 320)
            text: dialog.adding.length > 0 ? qsTr("Add %1").arg(dialog.adding.length + (dialog.iris ? 1 : 0)) : qsTr("Add")
            onClicked: dialog.go()
        }
    ]
}
