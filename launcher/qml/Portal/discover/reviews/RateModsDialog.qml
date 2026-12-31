import QtQuick
import Portal
import Portal.Backend
import "../"

// Recommend or don't, for everything in an instance on one page: the pack itself first, then what is not rated yet.
// Each press is saved by itself; there is nothing to send.
Dialog {
    id: dialog
    objectName: "rateMods"

    // The pack as a hit ({ id, type, title, icon }) or null, and the instance's files.
    property var pack: null
    property var items: []
    // In the order it was opened with: a row must not jump away under the pointer once it is rated.
    property var rows: []
    property string typed: ""
    // What is only there because other mods need it stays folded: few have an opinion on a library.
    property bool helpersToo: false
    readonly property int helpers: rows.filter(r => r.helper).length

    function begin(packHit, files) {
        const seen = {}
        const mods = []
        for (const it of files) {
            if (!it.favoriteKey || seen[it.favoriteKey])
                continue
            seen[it.favoriteKey] = true
            const hit = { id: it.favoriteKey, type: it.kind === "shaderpack" ? "shader" : it.kind }
            mods.push({ hit: hit, name: it.name, icon: String(it.icon), author: it.author, rated: Reviews.mine(hit).answer > 0, helper: it.neededByCount > 0 })
        }
        // A helper they rated is no longer one to leave out, and an instance of nothing but helpers shows them.
        for (const one of mods)
            one.helper = one.helper && !one.rated
        if (mods.every(m => m.helper))
            for (const one of mods)
                one.helper = false
        mods.sort((a, b) => a.helper !== b.helper ? (a.helper ? 1 : -1) : a.rated !== b.rated ? (a.rated ? 1 : -1) : a.name.localeCompare(b.name))
        pack = packHit
        typed = ""
        helpersToo = false
        field.clear()
        rows = mods
        open()
    }
    // What was played most, from every instance.
    function beginPlayed(list) {
        pack = null
        typed = ""
        helpersToo = false
        field.clear()
        rows = list
        open()
    }
    readonly property var shown: {
        const want = typed.trim().toLowerCase()
        return want.length === 0 ? (helpersToo ? rows : rows.filter(r => !r.helper)) : rows.filter(r => r.name.toLowerCase().includes(want))
    }
    readonly property int counted: rows.length - (helpersToo ? 0 : helpers)
    readonly property int done: Reviews.revision >= 0 ? rows.filter(r => (helpersToo || !r.helper) && Reviews.mine(r.hit).answer > 0).length : 0

    width: Math.min(720, roomWide - 48)
    title: qsTr("What would you recommend?")
    subtitle: qsTr("Friends see your answers on your profile and beside the mod. Nobody sees which instance it was.")

    Column {
        width: parent.width
        spacing: 12

        Rectangle {
            visible: dialog.pack !== null
            width: parent.width
            height: visible ? 76 : 0
            radius: Theme.radiusLg
            color: Theme.surface
            border.width: 1
            border.color: Theme.line

            DiscoverIcon {
                id: packIcon
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                size: 48
                source: dialog.pack ? dialog.pack.icon || "" : ""
                name: dialog.pack ? dialog.pack.title || "" : ""
            }
            Column {
                x: 76
                anchors.verticalCenter: parent.verticalCenter
                width: packRate.x - x - 12
                spacing: 2
                Label { width: parent.width; text: dialog.pack ? dialog.pack.title || "" : ""; role: "title" }
                Label { width: parent.width; text: packRate.wait.length > 0 ? packRate.wait : qsTr("The pack itself"); role: "small"; color: Theme.textMuted }
            }
            RateButtons {
                id: packRate
                objectName: "ratePack"
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                hit: dialog.pack
            }
        }
        SearchField {
            id: field
            visible: dialog.rows.length > 8
            width: parent.width
            placeholderText: qsTr("Find a mod")
            onTextChanged: dialog.typed = text
        }
        Label {
            visible: dialog.done > 0
            text: dialog.done === 1 ? qsTr("1 of %1 rated").arg(dialog.counted) : qsTr("%1 of %2 rated").arg(dialog.done).arg(dialog.counted)
            role: "small"
            color: Theme.textMuted
        }
        ListView {
            id: list
            objectName: "rateList"
            width: parent.width
            height: Math.min(contentHeight, 420)
            clip: true
            model: dialog.shown
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            ScrollBar.vertical: ScrollBar {}
            SmoothWheel { flickable: list }
            footer: Item {
                width: list.width
                height: visible ? 52 : 0
                visible: dialog.helpers > 0 && !dialog.helpersToo && dialog.typed.trim().length === 0
                Button {
                    objectName: "rateHelpers"
                    anchors.verticalCenter: parent.verticalCenter
                    variant: "ghost"
                    iconName: "chevron-down"
                    text: dialog.helpers === 1 ? qsTr("Show the one that is only there for other mods") : qsTr("Show %1 that are only there for other mods").arg(dialog.helpers)
                    // They join below: the list stays where it is.
                    onClicked: {
                        const at = list.contentY
                        dialog.helpersToo = true
                        list.forceLayout()
                        list.contentY = at
                    }
                }
            }

            delegate: Item {
                id: line
                required property var modelData
                required property int index
                width: list.width
                height: 54

                HoverHandler { id: over }
                Rectangle {
                    anchors.fill: parent
                    anchors.rightMargin: 10
                    radius: Theme.radius
                    color: over.hovered ? Theme.hover : "transparent"
                }
                DiscoverIcon {
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: 36
                    source: line.modelData.icon
                    name: line.modelData.name
                }
                Column {
                    x: 56
                    anchors.verticalCenter: parent.verticalCenter
                    width: thumbs.x - x - 12
                    spacing: 1
                    Label { width: parent.width; text: line.modelData.name; role: "strong" }
                    Label {
                        visible: text.length > 0
                        width: parent.width
                        text: thumbs.wait.length > 0 ? thumbs.wait : line.modelData.author
                        role: "small"
                        color: Theme.textDim
                    }
                }
                RateButtons {
                    id: thumbs
                    anchors.right: parent.right
                    anchors.rightMargin: 18
                    anchors.verticalCenter: parent.verticalCenter
                    hit: line.modelData.hit
                    roomy: list.width >= 620
                }
            }
        }
    }
    actions: [
        Button {
            objectName: "rateDone"
            variant: "primary"
            text: qsTr("Done")
            onClicked: dialog.close()
        }
    ]
}
