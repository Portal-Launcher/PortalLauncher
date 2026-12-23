import QtQuick
import Portal
import Portal.Backend
import "StatsWords.js" as Words
import "../Format.js" as Format

// Everything of one kind the game counted, read whole from the files when it opens, with a filter.
Dialog {
    id: sheet

    property string instanceId: ""
    property string placeKey: ""
    property string kind: "mined"
    property var modNames: ({})
    property string filter: ""

    // Whose numbers: see StatsGame.
    property var stats: Stats
    readonly property var answer: stats.list
    readonly property bool mine: answer.kind === kind && answer.place === placeKey && answer.instanceId === instanceId
    readonly property bool loading: !mine || answer.state !== "ready"
    readonly property var all: mine && answer.items ? answer.items : []
    readonly property var shown: {
        const f = filter.trim().toLowerCase()
        if (f.length === 0)
            return all
        return all.filter(i => i.name.toLowerCase().indexOf(f) >= 0 || Words.modName(i.space, modNames).toLowerCase().indexOf(f) >= 0)
    }
    readonly property real most: all.length > 0 ? all[0].n : 0

    function openFor(id, place, which, names) {
        instanceId = id
        placeKey = place
        kind = which
        modNames = names || ({})
        filter = ""
        field.text = ""
        stats.wantList(id, place, which)
        open()
        field.forceActiveFocus()
    }

    title: Words.kindLabel(kind)
    subtitle: loading ? qsTr("Reading the files") : qsTr("%Ln kinds", "", all.length)
    width: Math.min(520, roomWide - 48)

    Item {
        width: parent.width
        height: Math.min(520, Math.max(260, (sheet.parent ? sheet.parent.height : 800) - 260))

        SearchField {
            id: field
            objectName: "statsListFilter"
            width: parent.width
            placeholderText: qsTr("Filter")
            onTextChanged: sheet.filter = text
            Keys.onDownPressed: {
                if (rows.count === 0)
                    return
                if (rows.currentIndex < 0)
                    rows.currentIndex = 0
                rows.forceActiveFocus()
            }
        }

        Column {
            visible: sheet.loading
            y: field.height + 18
            width: parent.width
            spacing: 16

            Repeater {
                model: 6

                Skeleton {
                    required property int index
                    width: parent.width * (0.9 - index * 0.1)
                    height: 10
                }
            }
        }

        Label {
            visible: !sheet.loading && sheet.shown.length === 0
            y: field.height + 24
            width: parent.width
            text: sheet.all.length === 0 ? qsTr("Nothing counted yet") : qsTr("Nothing matches")
            role: "small"
            color: Theme.textDim
            horizontalAlignment: Text.AlignHCenter
        }

        ListView {
            id: rows
            objectName: "statsListRows"
            visible: !sheet.loading
            y: field.height + 12
            width: parent.width
            height: parent.height - y
            clip: true
            model: sheet.shown
            reuseItems: true
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: true
            activeFocusOnTab: true
            highlightMoveDuration: 0
            currentIndex: -1
            // Reached with Tab, it starts on the first row; Up from the first goes back to the filter.
            onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
            onCurrentIndexChanged: if (activeFocus && currentItem) Accessible.announce(currentItem.Accessible.name)
            Keys.onUpPressed: event => {
                if (currentIndex <= 0) {
                    field.forceActiveFocus()
                    event.accepted = true
                } else {
                    event.accepted = false
                }
            }
            // A new filter starts the list over.
            onModelChanged: currentIndex = -1

            Accessible.role: Accessible.List
            Accessible.name: sheet.title

            SmoothWheel {
                flickable: rows
            }
            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row
                required property var modelData
                required property int index
                readonly property bool modded: modelData.space !== "minecraft"
                width: rows.width - 12
                height: 36

                Accessible.role: Accessible.ListItem
                Accessible.name: row.modded ? qsTr("%1, %2, from %3").arg(modelData.name).arg(Words.count(modelData.n)).arg(Words.modName(modelData.space, sheet.modNames))
                                            : qsTr("%1, %2").arg(modelData.name).arg(Words.count(modelData.n))
                Accessible.selected: rows.currentIndex === row.index

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: -6
                    anchors.rightMargin: -6
                    radius: Theme.radiusSm
                    color: Theme.raised
                    visible: rows.activeFocus && rows.currentIndex === row.index
                }
                Label {
                    id: rank
                    width: 34
                    y: 6
                    text: Words.whole(row.index + 1)
                    role: "caption"
                    tabular: true
                    color: Theme.textDim
                }
                Label {
                    id: name
                    x: rank.width
                    y: 5
                    width: Math.min(implicitWidth, parent.width - x - amount.implicitWidth - (row.modded ? mod.implicitWidth + 8 : 0) - 12)
                    text: row.modelData.name
                    role: "small"
                    elide: Text.ElideRight
                }
                Label {
                    id: mod
                    visible: row.modded
                    anchors.left: name.right
                    anchors.leftMargin: 6
                    anchors.baseline: name.baseline
                    text: Words.modName(row.modelData.space, sheet.modNames)
                    role: "caption"
                    color: Theme.textDim
                }
                Label {
                    id: amount
                    anchors.right: parent.right
                    anchors.baseline: name.baseline
                    text: Words.count(row.modelData.n)
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
                Rectangle {
                    x: rank.width
                    y: 25
                    width: parent.width - x
                    height: 3
                    radius: 1.5
                    color: Theme.alpha(Theme.text, Theme.dark ? 0.05 : 0.06)

                    Rectangle {
                        width: sheet.most > 0 ? Math.max(3, parent.width * row.modelData.n / sheet.most) : 0
                        height: parent.height
                        radius: 1.5
                        color: Theme.alpha(Theme.accent, 0.7)
                    }
                }
            }
        }
    }
}
