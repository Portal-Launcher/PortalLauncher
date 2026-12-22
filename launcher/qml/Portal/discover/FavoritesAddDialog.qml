import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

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
    property var plan: ({})
    // Rows the player unticked, by key.
    property var unticked: ({})

    readonly property var instances: visible ? Favorites.instances() : []
    readonly property var adding: (plan.add || []).filter(r => unticked[r.key] !== true)
    readonly property int fitting: (plan.add || []).length
    readonly property string where: plan.instanceName || ""

    objectName: "favoritesAddDialog"
    title: hits ? qsTr("Add %1 to an instance").arg(named) : qsTr("Add favorites to an instance")
    width: Math.min(640, parent ? parent.width - 48 : 640)

    function openWith(projects, name, id) {
        hits = projects
        named = name
        start(id, "")
    }
    function openFor(id, list) {
        hits = null
        start(id, list)
    }
    function start(id, list) {
        instanceId = id !== "" ? id : instances.length > 0 ? instances[0].id : (Favorites.instances()[0] || { id: "" }).id
        listId = list || ""
        unticked = {}
        refresh()
        open()
    }

    function refresh() {
        plan = instanceId === "" ? ({}) : hits ? Favorites.planOf(instanceId, hits) : Favorites.plan(instanceId, listId)
    }

    function setTicked(key, on) {
        const next = Object.assign({}, unticked)
        if (on)
            delete next[key]
        else
            next[key] = true
        unticked = next
    }

    function go() {
        const keys = adding.map(r => r.key)
        if (keys.length === 0)
            return
        if (hits)
            Favorites.addHits(instanceId, hits, keys, named)
        else
            Favorites.addToInstance(instanceId, keys, listId)
        close()
    }

    onInstanceIdChanged: if (visible) { unticked = {}; refresh() }
    onListIdChanged: if (visible) { unticked = {}; refresh() }

    // What the instance has arrives a moment after the dialog opens the first time.
    Connections {
        target: Discover
        enabled: dialog.visible
        function onRevisionChanged() { dialog.refresh() }
    }
    Connections {
        target: Favorites
        enabled: dialog.visible
        function onChanged() { dialog.refresh() }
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
            width: dialog.hits ? parent.width : Math.round((parent.width - 10) * 0.6)
            searchable: true
            model: dialog.instances
            textRole: "name"
            currentIndex: dialog.instances.findIndex(i => i.id === dialog.instanceId)
            onActivated: index => dialog.instanceId = dialog.instances[index].id
            Accessible.name: qsTr("Instance")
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

    // The whole of it in one sentence, before any list.
    Label {
        objectName: "favoritesAddSummary"
        width: parent.width
        wrapMode: Text.WordWrap
        role: "strong"
        text: {
            const p = dialog.plan
            if (!p.total)
                return dialog.listId !== "" ? qsTr("Nothing in this list yet.") : qsTr("Nothing in Favorites yet.")
            const parts = [qsTr("%1 of %2 fit.").arg(dialog.fitting).arg(p.total)]
            const also = []
            if (p.there.length > 0)
                also.push(p.there.length === 1 ? qsTr("1 is already there") : qsTr("%1 are already there").arg(p.there.length))
            if (p.wontFit.length > 0)
                also.push(p.wontFit.length === 1 ? qsTr("1 doesn't fit") : qsTr("%1 don't fit").arg(p.wontFit.length))
            if (p.gone.length > 0)
                also.push(p.gone.length === 1 ? qsTr("1 is no longer listed") : qsTr("%1 are no longer listed").arg(p.gone.length))
            if (p.packs.length > 0)
                also.push(p.packs.length === 1 ? qsTr("1 is a modpack") : qsTr("%1 are modpacks").arg(p.packs.length))
            if (also.length > 0)
                parts.push(also.join(", ") + ".")
            return parts.join(" ")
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
        text: qsTr("%1 is running. They go in now and load the next time it starts.").arg(dialog.where)
        role: "small"
        color: Theme.warning
    }

    Section {
        visible: dialog.fitting > 0
        text: qsTr("Will be added, with anything they need")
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
                text: modelData.note
                role: "caption"
                color: Theme.textDim
            }
        }
    }

    Section {
        visible: (dialog.plan.wontFit || []).length > 0
        text: qsTr("Don't fit")
    }
    ListView {
        id: misfits
        visible: count > 0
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
                width: Math.min(implicitWidth, parent.width * 0.5)
                text: modelData.title
                color: Theme.textMuted
            }
            Label {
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
        text: qsTr("Already there, left as they are")
    }
    Label {
        visible: (dialog.plan.there || []).length > 0
        width: parent.width
        wrapMode: Text.WordWrap
        maximumLineCount: 4
        text: (dialog.plan.there || []).map(r => r.title).join(", ") + (dialog.plan.updates > 0 ? "  " + Format.count(dialog.plan.updates, qsTr("(1 has an update; Update all on the instance takes it)"), qsTr("(%1 have an update; Update all on the instance takes them)")) : "")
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
        text: qsTr("Modpacks are made as their own instance: %1").arg((dialog.plan.packs || []).map(r => r.title).join(", "))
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
            enabled: dialog.adding.length > 0
            width: Math.min(implicitWidth, 320)
            text: qsTr("Add %1").arg(dialog.adding.length)
            onClicked: dialog.go()
        }
    ]
}
