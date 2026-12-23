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
        // What is only there because other mods need it comes after what they chose themselves.
        mods.sort((a, b) => a.rated !== b.rated ? (a.rated ? 1 : -1) : a.helper !== b.helper ? (a.helper ? 1 : -1) : a.name.localeCompare(b.name))
        pack = packHit
        typed = ""
        field.clear()
        rows = mods
        open()
    }
    readonly property var shown: {
        const want = typed.trim().toLowerCase()
        return want.length === 0 ? rows : rows.filter(r => r.name.toLowerCase().includes(want))
    }
    readonly property int done: Reviews.revision >= 0 ? rows.filter(r => Reviews.mine(r.hit).answer > 0).length : 0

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
            text: dialog.done === 1 ? qsTr("1 of %1 rated").arg(dialog.rows.length) : qsTr("%1 of %2 rated").arg(dialog.done).arg(dialog.rows.length)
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
