import QtQuick
import QtQml.Models
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// Every screenshot taken in this instance, as a gallery by month. Pictures go by their id, which is where
// they are in the folder: the list changes under the player whenever the game saves another one.
FocusScope {
    id: tab

    property var host: null
    readonly property var inst: host.instance
    readonly property var shots: host.detail.screenshots
    // Set by the page: rows come once the tab is finished, and leave before it does (see InstancePage).
    property bool built: false
    readonly property real scrollY: list.visible ? list.contentY - list.originY + list.topMargin : 0

    readonly property int barHeight: 62
    readonly property int gap: 16
    readonly property int headHeight: 44
    // Three across also in a small window: two would leave room for no more than those two.
    readonly property int columns: Math.max(host.usable > 780 ? 3 : 2, Math.floor((host.usable + gap) / (290 + gap)))
    readonly property real tileWidth: Math.floor((host.usable - (columns - 1) * gap) / columns)
    readonly property real tileHeight: Math.round(tileWidth * 9 / 16)
    readonly property size decodeSize: tileWidth * Screen.devicePixelRatio > 480 ? Qt.size(640, 360) : Qt.size(480, 270)

    // What is shown: everything, the favorites, one place (a key of shots.places), or those taken with one player there.
    property bool favoritesOnly: false
    property string companion: ""
    property string place: ""
    readonly property var placeNow: place.length > 0 ? shots.places.find(p => p.key === place) ?? null : null
    readonly property bool filtered: favoritesOnly || place.length > 0 || companion.length > 0
    // The friends who were there when a picture was taken: [{ id, name, count, shots: { id: true } }], most pictures first.
    property var companions: []
    readonly property var companionNow: companions.find(c => c.id === companion) ?? null
    function readCompany() {
        const out = []
        const n = every.length
        // The pictures are newest first, so the ones of a stretch of time stand together.
        const firstBy = at => {
            let lo = 0
            let hi = n
            while (lo < hi) {
                const mid = (lo + hi) >> 1
                if (every[mid].taken <= at)
                    hi = mid
                else
                    lo = mid + 1
            }
            return lo
        }
        for (const one of n > 0 && inst ? Evenings.companyIn(inst.instanceId) : []) {
            if (!one.friend && one.id !== companion)
                continue
            const there = {}
            let count = 0
            for (let i = 0; i + 1 < one.spans.length; i += 2) {
                for (let at = firstBy(one.spans[i + 1]); at < n && every[at].taken >= one.spans[i]; at++) {
                    if (there[every[at].shotId] !== true) {
                        there[every[at].shotId] = true
                        count++
                    }
                }
            }
            if (count > 0)
                out.push({ id: one.id, name: one.name, count: count, shots: there })
        }
        companions = out.sort((a, b) => b.count - a.count)
    }
    // Every picture there is, and which ids those are. Read once each time they change: every look at shots.all makes
    // the whole list anew, and somebody may have thousands.
    property var every: []
    property var everyId: ({})
    readonly property int favoriteCount: Object.keys(shots.favorites).filter(id => everyId[id] === true).length

    // The pictures in sight, and the rows they are in: { head, text, start, count } or { start, items }.
    property var pictures: []
    property var rows: []
    // Which row each picture is in, and where each id is.
    property var rowOf: []
    property var indexOf: ({})

    property string cursorId: ""
    // The pointer put the cursor where it is: no ring around the picture until the keyboard is used.
    property bool byPointer: false
    readonly property int cursor: cursorId.length > 0 && indexOf[cursorId] !== undefined ? indexOf[cursorId] : -1
    property string anchorId: ""
    property var selection: ({})
    readonly property int selectionCount: Object.keys(selection).length

    // The heading a picture goes under, and the moment that part begins.
    function sectionOf(ms) {
        const now = new Date()
        const today = new Date(now.getFullYear(), now.getMonth(), now.getDate()).getTime()
        if (ms >= today)
            return { text: qsTr("Today"), from: today }
        const yesterday = new Date(now.getFullYear(), now.getMonth(), now.getDate() - 1).getTime()
        if (ms >= yesterday)
            return { text: qsTr("Yesterday"), from: yesterday }
        const d = new Date(ms)
        const name = Qt.locale().standaloneMonthName(d.getMonth(), Locale.LongFormat)
        return { text: (name.charAt(0).toUpperCase() + name.slice(1)) + " " + d.getFullYear(), from: new Date(d.getFullYear(), d.getMonth(), 1).getTime() }
    }

    function readAll() {
        every = shots.all
        everyId = picking(every.map(s => s.shotId))
        readCompany()
    }

    function picking(ids) {
        const out = {}
        for (const id of ids)
            out[id] = true
        return out
    }

    // `top`: another choice of pictures starts at its beginning; the same one that changed stays where it is.
    function rebuild(top) {
        const f = shots.favorites
        const next = filtered ? every.filter(s => (!favoritesOnly || f[s.shotId] === true) && (place.length === 0 || s.placeKey === place)
                                                   && (companion.length === 0 || (companionNow !== null && companionNow.shots[s.shotId] === true))) : every
        const out = []
        const where = []
        const byId = {}
        let i = 0
        while (i < next.length) {
            const section = sectionOf(next[i].taken)
            let end = i + 1
            while (end < next.length && next[end].taken >= section.from)
                end++
            out.push({ head: true, text: section.text, start: i, count: end - i })
            for (let at = i; at < end; at += columns) {
                const items = next.slice(at, Math.min(end, at + columns))
                for (let k = 0; k < items.length; k++) {
                    where.push(out.length)
                    byId[items[k].shotId] = at + k
                }
                out.push({ head: false, start: at, items: items })
            }
            i = end
        }
        // The one after a deleted picture takes its place under the keyboard.
        const was = cursor
        const y = list.contentY
        pictures = next
        rowOf = where
        indexOf = byId
        rows = out
        if (cursorId.length > 0 && byId[cursorId] === undefined)
            cursorId = next.length > 0 && was >= 0 ? next[Math.min(was, next.length - 1)].shotId : ""
        const kept = Object.keys(selection).filter(id => byId[id] !== undefined)
        if (kept.length !== selectionCount)
            selection = picking(kept)
        list.forceLayout()
        if (top)
            list.positionViewAtBeginning()
        else
            list.contentY = Math.max(list.originY - list.topMargin, Math.min(y, Math.max(list.originY - list.topMargin, list.originY + list.contentHeight - list.height + list.bottomMargin)))
    }

    Component.onCompleted: {
        readAll()
        rebuild(true)
    }
    onColumnsChanged: rebuild(false)
    Connections {
        target: Evenings
        function onChanged() {
            tab.readCompany()
            if (tab.companion.length > 0)
                tab.rebuild(false)
        }
    }
    Connections {
        target: tab.shots
        function onAllChanged() {
            // The place that was being looked at has lost its last picture.
            if (tab.place.length > 0 && !tab.shots.loading && tab.placeNow === null)
                tab.place = ""
            tab.readAll()
            tab.rebuild(false)
        }
        function onFavoritesChanged() {
            if (tab.favoritesOnly)
                tab.rebuild(false)
        }
    }

    // Carries pictures out of the window. The system runs the drag inside the call that starts it, and the list can change
    // meanwhile, so it starts from here and not from the tile that asked for it.
    Item {
        id: carrier
        // Fetched while the pointer is on the picture, so that it is there when a drag begins.
        property string picture: ""
        property string files: ""
        function take(uris) {
            files = uris
            Qt.callLater(start)
        }
        function leave() {
            files = ""
            Drag.active = false
        }
        function start() {
            if (files.length === 0)
                return
            Drag.mimeData = { "text/uri-list": files }
            Drag.active = true
        }
        Drag.dragType: Drag.Automatic
        Drag.supportedActions: Qt.CopyAction
        Drag.proposedAction: Qt.CopyAction
        Drag.imageSource: picture
        Drag.imageSourceSize: Qt.size(192, 108)
        Drag.hotSpot: Qt.point(96, 54)
    }

    function showOnly(favorites, key) {
        favoritesOnly = favorites
        place = key
        clearSelection()
        rebuild(true)
    }

    // From a world or a server: only what was taken there.
    function showPlace(key) {
        companion = ""
        showOnly(false, key)
    }
    // Only what was taken with this player there, empty for everybody.
    function showWith(id) {
        companion = id
        readCompany()
        showOnly(false, id.length > 0 ? "" : place)
    }

    function ids() {
        return pictures.filter(s => selection[s.shotId] === true).map(s => s.shotId)
    }
    // What a key or a menu acts on: what is picked, or the picture itself when it is not part of that.
    function acting(id) {
        return selectionCount > 0 && (id.length === 0 || selection[id] === true) ? ids() : id.length > 0 ? [id] : []
    }
    function clearSelection() {
        selection = ({})
        anchorId = ""
    }
    function toggle(id) {
        const next = Object.assign({}, selection)
        if (next[id] === true)
            delete next[id]
        else
            next[id] = true
        selection = next
        anchorId = id
    }
    function selectTo(id) {
        const from = indexOf[anchorId] ?? indexOf[id]
        const to = indexOf[id]
        const next = Object.assign({}, selection)
        for (let i = Math.min(from, to); i <= Math.max(from, to); i++)
            next[pictures[i].shotId] = true
        selection = next
        if (anchorId.length === 0)
            anchorId = id
    }
    function selectAll() {
        selection = picking(pictures.map(s => s.shotId))
    }
    function sectionPicked(row) {
        for (let i = row.start; i < row.start + row.count; i++)
            if (selection[pictures[i].shotId] !== true)
                return false
        return true
    }
    function toggleSection(row) {
        const off = sectionPicked(row)
        const next = Object.assign({}, selection)
        for (let i = row.start; i < row.start + row.count; i++) {
            if (off)
                delete next[pictures[i].shotId]
            else
                next[pictures[i].shotId] = true
        }
        selection = next
    }
    function pick(id, modifiers) {
        byPointer = true
        list.forceActiveFocus(Qt.MouseFocusReason)
        cursorId = id
        if (modifiers & Qt.ShiftModifier)
            selectTo(id)
        else
            toggle(id)
    }

    function openShot(id) {
        cursorId = id
        host.showShots(filtered ? pictures.map(s => s.shotId) : null, id, last => {
            if (tab.indexOf[last] === undefined)
                return
            tab.cursorId = last
            tab.reveal()
        })
    }
    function star(list) {
        const f = shots.favorites
        shots.favorite(list, list.some(id => f[id] !== true))
    }
    function useForWorld(id, world) {
        const token = shots.useForWorld(shotOf(id), world.folder)
        if (token === 0)
            return
        const worlds = host.detail.worlds
        const from = shots
        worlds.refresh()
        host.offerUndo(qsTr("%1 has a new picture").arg(world.name), () => {
            if (from.takePictureBack(token))
                worlds.refresh()
        })
    }
    function shotOf(id) {
        return pictures[indexOf[id]] ?? null
    }

    // Keeps the picture in hand in sight, clear of the pinned bar and the one at the bottom.
    function reveal() {
        if (cursor < 0)
            return
        const row = rowOf[cursor]
        list.positionViewAtIndex(row, ListView.Contain)
        const at = list.itemAtIndex(row)
        if (!at)
            return
        const above = host.inset + barHeight
        const below = selectionCount > 0 ? 80 : 12
        if (at.y < list.contentY + above)
            list.contentY = at.y - above
        else if (at.y + at.height > list.contentY + list.height - below)
            list.contentY = at.y + at.height - list.height + below
    }

    // Where an arrow goes from here, or -1 at an edge: then the key goes on to whatever is beside the grid.
    function next(key) {
        const n = pictures.length
        if (n === 0)
            return -1
        if (cursor < 0)
            return 0
        const r = rowOf[cursor]
        const column = cursor - rows[r].start
        if (key === Qt.Key_Left)
            return column > 0 ? cursor - 1 : -1
        if (key === Qt.Key_Right)
            return column < rows[r].items.length - 1 ? cursor + 1 : -1
        const step = key === Qt.Key_Up ? -1 : 1
        for (let i = r + step; i >= 0 && i < rows.length; i += step)
            if (!rows[i].head)
                return rows[i].start + Math.min(column, rows[i].items.length - 1)
        return -1
    }

    function showMenu(id, anchor, x, y) {
        shotMenu.target = id
        shotMenu.popup(anchor, x, y)
    }

    function lab(c) {
        if (c.what === "favorite")
            shots.favorite(pictures.slice(c.from || 0, (c.from || 0) + (c.count || 1)).map(s => s.shotId), c.on !== false)
        else if (c.what === "pick")
            selection = picking(pictures.slice(c.from || 0, (c.from || 0) + (c.count || 1)).map(s => s.shotId))
        else if (c.what === "only")
            showOnly(c.favorites === true, c.place !== undefined ? shots.places[c.place].key : "")
        else if (c.what === "deleteShots")
            shots.remove(acting(""))
        else if (c.what === "menu" && pictures.length > 0)
            showMenu(pictures[c.index || 0].shotId, list, host.gutter + 120, host.inset + barHeight + 120)
        else if (c.what === "places")
            placeButton.clicked()
        else if (c.what === "open" && pictures.length > 0)
            openShot(pictures[c.index || 0].shotId)
        else if (c.what === "world" && pictures.length > 0)
            useForWorld(pictures[c.index || 0].shotId, host.detail.worlds.all[c.world || 0])
    }

    ListView {
        id: list
        objectName: "shotList"
        anchors.fill: parent
        visible: tab.pictures.length > 0
        topMargin: tab.host.fullInset + tab.barHeight
        bottomMargin: 28 + (tab.selectionCount > 0 ? 70 : 0)
        model: tab.built ? tab.rows : null
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        cacheBuffer: 400
        // A press and a drag on a picture carry it out of the window, so the list does not follow the
        // pointer; the wheel, the touchpad and the bar scroll it.
        interactive: false
        activeFocusOnTab: true
        keyNavigationEnabled: false
        focus: true

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Screenshots")

        // Coming to the grid with the keyboard puts it on the first picture in sight.
        onActiveFocusChanged: {
            if (!activeFocus)
                tab.byPointer = false
            if (!activeFocus || tab.byPointer || tab.cursor >= 0 || tab.pictures.length === 0)
                return
            let row = indexAt(tab.host.gutter + 20, contentY + tab.host.inset + tab.barHeight + tab.headHeight + 20)
            if (row >= 0 && tab.rows[row].head)
                row++
            tab.cursorId = tab.pictures[row >= 0 && row < tab.rows.length ? tab.rows[row].start : 0].shotId
        }

        SmoothWheel {
            flickable: list
        }
        // A list that does not follow the pointer does not take the touchpad either.
        WheelHandler {
            target: null
            acceptedDevices: PointerDevice.TouchPad
            onWheel: event => {
                const top = list.originY - list.topMargin
                const bottom = Math.max(top, list.originY + list.contentHeight - list.height + list.bottomMargin)
                const dy = event.pixelDelta.y !== 0 ? event.pixelDelta.y : event.angleDelta.y / 4
                list.contentY = Math.max(top, Math.min(bottom, list.contentY - dy))
            }
        }
        // Beside the pictures: nothing is picked any more.
        TapHandler {
            onTapped: tab.clearSelection()
        }
        ScrollBar.vertical: ScrollBar {
            topPadding: tab.host.inset + tab.barHeight + 3
        }

        Keys.onPressed: event => {
            const shift = (event.modifiers & Qt.ShiftModifier) !== 0
            const ctrl = (event.modifiers & Qt.ControlModifier) !== 0
            tab.byPointer = false
            switch (event.key) {
            case Qt.Key_Right:
            case Qt.Key_Left:
            case Qt.Key_Down:
            case Qt.Key_Up: {
                const to = tab.next(event.key)
                if (to < 0)
                    return
                if (shift && tab.anchorId.length === 0)
                    tab.anchorId = tab.cursorId
                tab.cursorId = tab.pictures[to].shotId
                if (shift)
                    tab.selectTo(tab.cursorId)
                tab.reveal()
                break
            }
            case Qt.Key_Home:
            case Qt.Key_End:
                if (tab.pictures.length === 0)
                    return
                tab.cursorId = tab.pictures[event.key === Qt.Key_Home ? 0 : tab.pictures.length - 1].shotId
                tab.reveal()
                break
            case Qt.Key_Return:
            case Qt.Key_Enter:
                if (tab.cursor < 0)
                    return
                if (!event.isAutoRepeat)
                    tab.selectionCount > 0 ? tab.toggle(tab.cursorId) : tab.openShot(tab.cursorId)
                break
            case Qt.Key_Space:
                if (tab.cursor < 0)
                    return
                if (!event.isAutoRepeat)
                    tab.selectionCount > 0 || ctrl ? tab.toggle(tab.cursorId) : tab.openShot(tab.cursorId)
                break
            case Qt.Key_A:
                if (!ctrl)
                    return
                tab.selectAll()
                break
            case Qt.Key_C:
                if (!ctrl || tab.acting(tab.cursorId).length === 0)
                    return
                tab.shots.copy(tab.acting(tab.cursorId))
                break
            case Qt.Key_Delete:
                if (tab.selectionCount === 0 && tab.cursor < 0)
                    return
                if (!event.isAutoRepeat)
                    tab.shots.remove(tab.selectionCount > 0 ? tab.ids() : [tab.cursorId])
                break
            case Qt.Key_Escape:
                if (tab.selectionCount === 0)
                    return
                tab.clearSelection()
                break
            case Qt.Key_Menu:
            case Qt.Key_F10: {
                if (tab.cursor < 0 || (event.key === Qt.Key_F10 && !shift))
                    return
                const at = list.itemAtIndex(tab.rowOf[tab.cursor])
                const column = tab.cursor - tab.rows[tab.rowOf[tab.cursor]].start
                tab.showMenu(tab.cursorId, at || list, tab.host.gutter + column * (tab.tileWidth + tab.gap) + 20, at ? 40 : 200)
                break
            }
            default:
                return
            }
            event.accepted = true
        }

        delegate: Item {
            id: rowItem

            required property var modelData

            width: list.width
            height: modelData.head ? tab.headHeight : tab.tileHeight + tab.gap

            // The heading of a month. A click picks all of it.
            Loader {
                active: rowItem.modelData.head
                x: tab.host.gutter
                width: tab.host.usable
                height: parent.height
                sourceComponent: Item {
                    id: heading
                    readonly property var row: rowItem.modelData
                    readonly property bool picked: tab.selectionCount > 0 && row.head && tab.sectionPicked(row)

                    Row {
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 10
                        spacing: 8

                        Label {
                            id: headingText
                            text: heading.row.text ?? ""
                            role: "strong"
                        }
                        Label {
                            anchors.baseline: headingText.baseline
                            text: InstanceWords.count(heading.row.count ?? 0)
                            role: "small"
                            tabular: true
                            color: Theme.textMuted
                        }
                        Label {
                            anchors.baseline: headingText.baseline
                            visible: headHover.hovered || heading.picked
                            text: heading.picked ? qsTr("Clear") : qsTr("Select all")
                            role: "small"
                            color: Theme.accentText
                        }
                        HoverHandler {
                            id: headHover
                            cursorShape: Qt.PointingHandCursor
                        }
                        TapHandler {
                            gesturePolicy: TapHandler.ReleaseWithinBounds
                            onTapped: tab.toggleSection(heading.row)
                        }
                    }
                }
            }
            Row {
                visible: !rowItem.modelData.head
                x: tab.host.gutter
                spacing: tab.gap

                Repeater {
                    model: tab.columns

                    InstanceShotTile {
                        id: shotTile
                        objectName: "shotTile"
                        required property int index
                        readonly property string shotId: shot ? shot.shotId : ""

                        width: tab.tileWidth
                        height: tab.tileHeight
                        decodeSize: tab.decodeSize
                        shot: rowItem.modelData.head ? null : rowItem.modelData.items[index] ?? null
                        starred: shot !== null && tab.shots.favorites[shotId] === true
                        selected: shot !== null && tab.selection[shotId] === true
                        selecting: tab.selectionCount > 0
                        current: shot !== null && tab.cursorId === shotId && list.activeFocus && !tab.byPointer
                        onHovered: carrier.picture = shot.thumbnail
                        onCarryRequested: carrier.take(tab.shots.uriList(tab.acting(shotId)))
                        onCarryLeft: carrier.leave()
                        onActivated: modifiers => {
                            if (selecting || (modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                                tab.pick(shotId, modifiers)
                            else
                                tab.openShot(shotId)
                        }
                        onCheckRequested: modifiers => tab.pick(shotId, modifiers)
                        onStarRequested: tab.star([shotId])
                        onCoverRequested: tab.shots.useAsCover(shot)
                        onMenuRequested: at => tab.showMenu(shotId, shotTile, at.x, at.y)
                    }
                }
            }
        }
    }

    // An empty frame where the first one lands.
    EmptyList {
        objectName: "noScreenshots"
        outlined: false
        visible: tab.every.length === 0 && !tab.shots.loading
        x: tab.host.gutter
        y: tab.host.fullInset + tab.barHeight
        width: tab.tileWidth
        height: tab.tileHeight
        radius: Theme.radiusLg
        stacked: true
        text: qsTr("Take a screenshot in game and it shows up here")

        Button {
            size: "sm"
            iconName: "play"
            text: qsTr("Play")
            onClicked: Library.launch(tab.inst)
        }
    }
    EmptyState {
        objectName: "noShotsMatch"
        anchors.fill: parent
        anchors.topMargin: tab.host.fullInset + tab.barHeight
        visible: tab.every.length > 0 && tab.pictures.length === 0
        quiet: true
        title: tab.companion.length > 0 ? qsTr("No screenshots like that") : tab.place.length > 0 ? qsTr("No favorites from here") : qsTr("No favorites yet")
        detail: tab.companion.length > 0 ? qsTr("Fewer filters show more.") : tab.place.length > 0 ? "" : qsTr("Select the star on a screenshot to add it here.")

        Button {
            text: qsTr("Show all")
            onClicked: tab.showPlace("")
        }
    }

    Rectangle {
        y: tab.host.inset
        width: parent.width
        height: tab.barHeight
        color: Theme.window

        MouseArea {
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.AllButtons
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Theme.line
            opacity: tab.scrollY > 2 ? 1 : 0
        }
        Label {
            visible: tab.every.length === 0
            x: tab.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            text: tab.shots.loading ? qsTr("Looking for screenshots") : qsTr("No screenshots")
            color: Theme.textMuted
        }
        Row {
            visible: tab.every.length > 0
            x: tab.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            InstanceFilterChip {
                objectName: "shotsAll"
                anchors.verticalCenter: parent.verticalCenter
                checkable: false
                checked: !tab.filtered
                text: qsTr("All")
                count: tab.every.length
                onClicked: tab.showPlace("")
            }
            InstanceFilterChip {
                objectName: "shotsFavorites"
                anchors.verticalCenter: parent.verticalCenter
                checkable: false
                checked: tab.favoritesOnly
                text: qsTr("Favorites")
                count: tab.favoriteCount
                onClicked: tab.showOnly(!tab.favoritesOnly, tab.place)
            }
            Item {
                width: 4
                height: 1
            }
            Button {
                id: placeButton
                objectName: "shotsPlace"
                visible: tab.shots.places.length > 0
                variant: "ghost"
                size: "sm"
                iconName: "map-pin"
                trailingIconName: "chevron-down"
                text: tab.placeNow ? tab.shorter(tab.placeNow.name) : qsTr("Anywhere")
                tip: qsTr("Taken in one world or on one server")
                onClicked: placeMenu.popup(placeButton, 0, placeButton.height + 6)

                Menu {
                    id: placeMenu
                    width: 300

                    Instantiator {
                        active: placeMenu.visible
                        model: [{ key: "", name: qsTr("Anywhere"), count: tab.every.length }].concat(tab.shots.places)
                        delegate: MenuItem {
                            required property var modelData
                            text: tab.shorter(modelData.name) + "  (" + InstanceWords.count(modelData.count) + ")"
                            checkable: true
                            autoExclusive: true
                            checked: tab.place === modelData.key
                            onTriggered: tab.showOnly(tab.favoritesOnly, modelData.key)
                        }
                        onObjectAdded: (index, object) => placeMenu.insertItem(index, object)
                        onObjectRemoved: (index, object) => placeMenu.removeItem(object)
                    }
                }
            }
            Button {
                id: companyButton
                objectName: "shotsCompany"
                visible: tab.companions.length > 0 || tab.companion.length > 0
                variant: "ghost"
                size: "sm"
                iconName: "users"
                trailingIconName: "chevron-down"
                text: tab.companionNow ? qsTr("with %1").arg(tab.shorter(tab.companionNow.name)) : qsTr("With anyone")
                tip: qsTr("Taken while a friend was in the same game")
                onClicked: companyMenu.popup(companyButton, 0, companyButton.height + 6)

                Menu {
                    id: companyMenu
                    width: 260

                    Instantiator {
                        active: companyMenu.visible
                        model: [{ id: "", name: qsTr("With anyone"), count: tab.every.length }].concat(tab.companions)
                        delegate: MenuItem {
                            required property var modelData
                            text: tab.shorter(modelData.name) + "  (" + InstanceWords.count(modelData.count) + ")"
                            checkable: true
                            autoExclusive: true
                            checked: tab.companion === modelData.id
                            onTriggered: {
                                tab.companion = modelData.id
                                tab.showOnly(tab.favoritesOnly, tab.place)
                            }
                        }
                        onObjectAdded: (index, object) => companyMenu.insertItem(index, object)
                        onObjectRemoved: (index, object) => companyMenu.removeItem(object)
                    }
                }
            }
        }
        Button {
            anchors.right: parent.right
            anchors.rightMargin: tab.host.gutter
            anchors.verticalCenter: parent.verticalCenter
            iconName: "folder-open"
            text: tab.host.usable > 640 ? qsTr("Open folder") : ""
            tip: tab.host.usable > 640 ? "" : qsTr("Open folder")
            onClicked: tab.shots.openFolder()
        }
    }

    function shorter(name) {
        return name.length > 30 ? name.substring(0, 29) + "..." : name
    }

    InstanceBulkBar {
        id: bulk
        objectName: "shotsBulk"
        readonly property var picked: shown ? tab.ids() : []
        readonly property bool allStarred: picked.length > 0 && picked.every(id => tab.shots.favorites[id] === true)
        shown: tab.selectionCount > 0
        text: qsTr("%Ln selected", "", tab.selectionCount)
        onCleared: tab.clearSelection()

        Button {
            variant: "ghost"
            iconName: bulk.allStarred ? "star-off" : "star"
            text: bulk.allStarred ? qsTr("Remove favorite") : qsTr("Favorite")
            onClicked: tab.star(tab.ids())
        }
        Button {
            variant: "ghost"
            iconName: "copy"
            text: qsTr("Copy")
            onClicked: tab.shots.copy(tab.ids())
        }
        Button {
            variant: "ghost"
            iconName: "folder-down"
            text: qsTr("Save to a folder")
            onClicked: tab.shots.saveTo(tab.ids())
        }
        Button {
            objectName: "shotsDelete"
            variant: "ghost"
            iconName: "trash-2"
            text: qsTr("Delete")
            onClicked: tab.shots.remove(tab.ids())
        }
    }

    Menu {
        id: shotMenu

        property string target: ""
        // The menu speaks for everything picked when this picture is part of it, and for this one alone otherwise.
        readonly property var ids: visible ? tab.acting(target) : []
        readonly property bool many: ids.length > 1

        MenuItem {
            visible: !shotMenu.many
            text: qsTr("Open")
            iconName: "maximize-2"
            onTriggered: tab.openShot(shotMenu.target)
        }
        MenuItem {
            text: tab.selection[shotMenu.target] === true ? qsTr("Deselect") : qsTr("Select")
            iconName: "circle-check"
            onTriggered: tab.toggle(shotMenu.target)
        }
        MenuItem {
            readonly property bool off: shotMenu.ids.length > 0 && shotMenu.ids.every(id => tab.shots.favorites[id] === true)
            text: off ? qsTr("Remove from favorites") : qsTr("Add to favorites")
            iconName: off ? "star-off" : "star"
            onTriggered: tab.star(tab.acting(shotMenu.target))
        }
        MenuSeparator {}
        MenuItem {
            text: shotMenu.many ? qsTr("Copy %Ln screenshots", "", shotMenu.ids.length) : qsTr("Copy")
            iconName: "copy"
            onTriggered: tab.shots.copy(tab.acting(shotMenu.target))
        }
        MenuItem {
            text: qsTr("Save to a folder")
            iconName: "folder-down"
            onTriggered: tab.shots.saveTo(tab.acting(shotMenu.target))
        }
        MenuItem {
            visible: !shotMenu.many
            text: qsTr("Show in folder")
            iconName: "folder-open"
            onTriggered: tab.shots.showInFolder(tab.shotOf(shotMenu.target))
        }
        MenuItem {
            visible: !shotMenu.many
            text: qsTr("Use as cover")
            iconName: "image"
            onTriggered: tab.shots.useAsCover(tab.shotOf(shotMenu.target))
        }
        Menu {
            id: worldPicture
            title: qsTr("Use as a world's picture")
            iconName: "earth"
            enabled: !shotMenu.many && tab.host.detail.worlds.all.length > 0
            // The world it was taken in comes first.
            Instantiator {
                active: shotMenu.visible
                asynchronous: true
                model: {
                    const shot = shotMenu.visible ? tab.shotOf(shotMenu.target) : null
                    const own = w => shot !== null && shot.placeKey === tab.shots.worldKey(w.folder) ? 0 : 1
                    return tab.host.detail.worlds.all.slice().sort((a, b) => own(a) - own(b))
                }
                delegate: MenuItem {
                    required property var modelData
                    text: tab.shorter(modelData.name)
                    onTriggered: tab.useForWorld(shotMenu.target, modelData)
                }
                onObjectAdded: (index, object) => worldPicture.insertItem(index, object)
                onObjectRemoved: (index, object) => worldPicture.removeItem(object)
            }
        }
        MenuSeparator {}
        MenuItem {
            objectName: "shotMenuDelete"
            text: shotMenu.many ? qsTr("Delete %Ln screenshots", "", shotMenu.ids.length) : qsTr("Delete")
            iconName: "trash-2"
            destructive: true
            onTriggered: tab.shots.remove(tab.acting(shotMenu.target))
        }
    }
}
