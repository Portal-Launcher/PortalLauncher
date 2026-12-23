import QtQuick
import Portal
import Portal.Backend
import "../instance"
import "PeopleLinks.js" as PeopleLinks

// The accounts on your profile. None is typed: you sign in at the site, and it tells Portal who you are there. Here they
// are connected and taken off again, shown or not, and put in order, by dragging or with the arrow keys.
Column {
    id: accounts

    // The sites on the profile, in order. chosen() says what they should be.
    property var shown: []
    signal chosen(var sites)

    readonly property var connected: People.mine.connections || []
    // Those on the profile first, in their order, then the others.
    readonly property var rows: {
        const of = site => connected.find(c => c.site === site)
        const on = shown.filter(site => of(site) !== undefined)
        return on.concat(connected.map(c => c.site).filter(site => on.indexOf(site) < 0)).map(of)
    }
    readonly property int on: shown.filter(site => connected.some(c => c.site === site)).length
    // Where another account can come from. One that brings several stays until it brought them all.
    readonly property var open: (People.mine.connect || []).filter(way => way.gives.some(site => !connected.some(c => c.site === site)))
    // One that is connected itself is asked again from its own line; the others are lines of their own.
    readonly property var ways: open.filter(way => !connected.some(c => c.site === way.at))
    function missing(way) { return way.gives.filter(site => site !== way.at && !connected.some(c => c.site === site)) }
    function connectTo(site) {
        problem = ""
        waiting = ""
        People.connectSite(site)
    }

    property string waiting: ""        // the site that is open in the browser
    property string problem: ""
    // While one is dragged: which, and the place it would have now.
    property int held: -1
    property int over: -1
    // Room for the handles, which are there once two have an order.
    property real indent: on > 1 ? 34 : 0
    Behavior on indent {
        enabled: accounts.moved.length > 0 && !Theme.reduceMotion
        NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic }
    }

    // The rows are made anew in the new order. Each slides there from where it was, so the eye can follow it.
    property var was: ({})
    property string moved: ""          // the one it was done to, which goes over the others
    property string flipped: ""        // the one whose switch was pressed
    function reorder(sites, site) {
        const from = {}
        for (let i = 0; i < lines.count; ++i)
            from[lines.itemAt(i).site] = lines.itemAt(i).y
        moved = site
        held = -1
        was = from
        chosen(sites)
        was = {}
    }

    function toggle(site, byKeyboard) {
        const list = shown.filter(s => connected.some(c => c.site === s))
        flipped = site
        reorder(list.indexOf(site) >= 0 ? list.filter(s => s !== site) : list.concat([site]), site)
        flipped = ""
        // The rows are made anew in the new order; the keyboard stays on the switch it pressed.
        Qt.callLater(() => { const there = lines.itemAt(rows.findIndex(r => r.site === site)); if (there) there.takeSwitch(byKeyboard) })
    }
    function move(from, to) {
        if (to < 0 || to >= on || from === to)
            return
        const list = rows.slice(0, on).map(r => r.site)
        list.splice(to, 0, list.splice(from, 1)[0])
        reorder(list, list[to])
    }
    // With the keyboard, which stays on the one it moved. The list does it: the row that was pressed is gone by then.
    function step(from, to) {
        if (to < 0 || to >= on)
            return
        move(from, to)
        Qt.callLater(() => { const there = lines.itemAt(to); if (there) there.take() })
    }
    function names(sites) {
        const said = sites.map(PeopleLinks.siteName)
        return said.length < 2 ? said.join("") : qsTr("%1 and %2").arg(said.slice(0, -1).join(", ")).arg(said[said.length - 1])
    }
    // For scripted runs.
    function probe() { return { rows: rows.map(r => r.site), on: on, ways: ways.map(w => w.at), waiting: waiting, problem: problem } }

    spacing: 16

    // Back here without a new account, there is nothing to finish: one that comes later shows by itself.
    readonly property bool here: Window.active
    onHereChanged: if (here) waiting = ""
    onConnectedChanged: if (waiting.length > 0 && connected.some(c => c.site === waiting)) waiting = ""

    Connections {
        target: People
        function onConnectAnswered(site, problem) {
            accounts.problem = problem
            accounts.waiting = problem.length > 0 ? "" : site
        }
    }

    Item {
        id: list
        readonly property int step: 60
        width: parent.width
        height: accounts.rows.length * step
        visible: accounts.rows.length > 0

        Repeater {
            id: lines
            model: accounts.rows
            // An account that came or went meanwhile makes the rows anew, and the one in hand is gone.
            onItemRemoved: accounts.held = -1

            Item {
                id: line
                required property var modelData
                required property int index
                readonly property string site: modelData.site
                // Asked by name: the count may still be the old one while the rows are made.
                readonly property bool isOn: accounts.shown.indexOf(site) >= 0
                // Its switch was just pressed: it starts as it was and goes over, like any other.
                property bool turning: accounts.flipped === site
                // The others make room for the one that is dragged.
                readonly property int place: accounts.held < 0 || accounts.held === index ? index
                                           : accounts.held < index && index <= accounts.over ? index - 1
                                           : accounts.over <= index && index < accounts.held ? index + 1 : index
                readonly property real home: place * list.step
                objectName: "account-" + site

                width: list.width
                height: list.step
                // How far it still is from its place, while it slides there.
                property real away: 0
                readonly property bool lifted: drag.active || (slide.running && accounts.moved === site)
                y: home + away
                z: lifted ? 2 : 1
                function comeFrom(top) {
                    if (top === undefined || top === home || Theme.reduceMotion)
                        return
                    away = top - home
                    slide.restart()
                }
                Component.onCompleted: {
                    comeFrom(accounts.was[site])
                    turning = false
                }
                NumberAnimation { id: slide; target: line; property: "away"; to: 0; duration: Theme.normal; easing.type: Easing.OutCubic }
                Behavior on y {
                    enabled: !drag.active && accounts.held >= 0 && !Theme.reduceMotion
                    NumberAnimation { duration: Theme.fast; easing.type: Easing.OutCubic }
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: -8
                    anchors.rightMargin: -8
                    visible: line.lifted
                    radius: Theme.radius
                    color: Theme.raised
                    border.width: 1
                    border.color: Theme.lineStrong
                }
                Rectangle {
                    visible: line.place > 0 && !line.lifted
                    width: parent.width
                    height: 1
                    color: Theme.line
                }

                Item {
                    id: grip
                    objectName: "accountMove-" + line.site
                    width: 30
                    height: 40
                    x: -6
                    anchors.verticalCenter: parent.verticalCenter
                    // Only what is on the profile has a place there.
                    enabled: line.isOn && accounts.on > 1
                    opacity: enabled ? accounts.indent / 34 : 0
                    activeFocusOnTab: enabled

                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("%1, place %2 of %3").arg(PeopleLinks.siteName(line.site)).arg(line.index + 1).arg(accounts.on)
                    Accessible.description: qsTr("The up and down arrow keys move it.")
                    Keys.onUpPressed: accounts.step(line.index, line.index - 1)
                    Keys.onDownPressed: accounts.step(line.index, line.index + 1)

                    Icon {
                        anchors.centerIn: parent
                        name: "grip-vertical"
                        size: 18
                        color: hover.hovered || drag.active ? Theme.text : Theme.textDim
                    }
                    FocusRing { visible: grip.activeFocus }
                    HoverHandler { id: hover; cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor }
                    DragHandler {
                        id: drag
                        target: line
                        xAxis.enabled: false
                        yAxis.enabled: true
                        yAxis.minimum: 0
                        yAxis.maximum: (accounts.on - 1) * list.step
                        onActiveChanged: {
                            if (active) {
                                slide.stop()
                                line.away = 0
                                accounts.over = line.index
                                accounts.held = line.index
                                return
                            }
                            const [from, to, top] = [line.index, accounts.over, line.y]
                            if (from !== to) {
                                accounts.move(from, to)
                                return
                            }
                            accounts.held = -1
                            accounts.moved = line.site
                            line.y = Qt.binding(() => line.home + line.away)
                            line.comeFrom(top)
                        }
                    }
                    Binding {
                        target: accounts
                        property: "over"
                        value: Math.max(0, Math.min(accounts.on - 1, Math.round(line.y / list.step)))
                        when: drag.active
                        restoreMode: Binding.RestoreNone
                    }
                }
                function take() { grip.forceActiveFocus(Qt.TabFocusReason) }
                function takeSwitch(byKeyboard) { shows.forceActiveFocus(byKeyboard ? Qt.TabFocusReason : Qt.OtherFocusReason) }

                SiteMark {
                    id: brand
                    x: accounts.indent
                    anchors.verticalCenter: parent.verticalCenter
                    site: line.site
                    size: 22
                    color: line.isOn ? Theme.text : Theme.textMuted
                    opacity: line.isOn ? 1 : 0.6
                }
                Column {
                    x: brand.x + brand.width + 14
                    width: parent.width - x - tools.width - 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    opacity: line.isOn ? 1 : 0.6
                    Label { width: parent.width; text: PeopleLinks.siteName(line.site); role: "strong" }
                    Label { width: parent.width; text: line.modelData.name; textFormat: Text.PlainText; color: Theme.textMuted }
                }
                Row {
                    id: tools
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10

                    // What was added there since comes along when you sign in again. A channel that came by its title alone,
                    // which others can use too, gets its @name that way, and with it the check mark.
                    Button {
                        objectName: "accountAgain-" + line.site
                        readonly property bool title: line.site === "youtube" && line.modelData.name[0] !== "@"
                        readonly property var way: (title ? People.mine.connect || [] : accounts.open).find(w => w.at === line.site) || null
                        visible: way !== null
                        anchors.verticalCenter: parent.verticalCenter
                        variant: "ghost"
                        size: "sm"
                        text: title ? qsTr("Show your @name") : qsTr("Check for new accounts")
                        trailingIconName: "arrow-up-right"
                        busy: People.connecting === line.site
                        enabled: People.connecting.length === 0
                        tip: title ? qsTr("Sign in to YouTube, and your profile shows your @name with a check mark. Others can use the same title.")
                           : way ? qsTr("Finds %1, if you connected them on %2.").arg(accounts.names(accounts.missing(way))).arg(PeopleLinks.siteName(line.site)) : ""
                        Accessible.description: tip + " " + qsTr("Opens in your browser")
                        onClicked: accounts.connectTo(line.site)
                    }
                    Switch {
                        id: shows
                        objectName: "accountOn-" + line.site
                        anchors.verticalCenter: parent.verticalCenter
                        checked: line.isOn !== line.turning
                        Accessible.name: qsTr("Show %1 on your profile").arg(PeopleLinks.siteName(line.site))
                        onToggled: accounts.toggle(line.site, shows.visualFocus)
                    }
                    // Modrinth is connected for the whole launcher, and taken off there.
                    IconButton {
                        objectName: "accountDrop-" + line.site
                        anchors.verticalCenter: parent.verticalCenter
                        opacity: line.site === "modrinth" ? 0 : 1
                        enabled: line.site !== "modrinth"
                        iconName: "unlink"
                        tip: qsTr("Disconnect %1").arg(PeopleLinks.siteName(line.site))
                        onClicked: {
                            const site = line.site
                            sure.build().ask(qsTr("Disconnect %1?").arg(PeopleLinks.siteName(site)),
                                             qsTr("This removes %1 from your profile.").arg(line.modelData.name),
                                             qsTr("Disconnect"), () => People.disconnectSite(site))
                        }
                    }
                }
            }
        }
    }

    // Where another can come from: each a row like those above, with what it brings in the words.
    Column {
        width: parent.width
        visible: accounts.ways.length > 0

        Repeater {
            model: accounts.ways

            Item {
                id: way
                required property var modelData
                required property int index
                readonly property string site: PeopleLinks.siteName(modelData.at)
                readonly property var also: accounts.missing(modelData)
                width: accounts.width
                height: Math.max(list.step, about.height + 20)

                Rectangle {
                    visible: way.index > 0 || accounts.rows.length > 0
                    width: parent.width
                    height: 1
                    color: Theme.line
                }
                SiteMark {
                    id: from
                    // Under the marks of the accounts above.
                    x: accounts.indent
                    anchors.verticalCenter: parent.verticalCenter
                    site: way.modelData.at
                    size: 22
                }
                Column {
                    id: about
                    x: from.x + from.width + 14
                    width: parent.width - x - go.width - 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Label {
                        width: parent.width
                        text: way.site
                        role: "strong"
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                    Label {
                        visible: way.also.length > 0
                        width: parent.width
                        text: qsTr("Also brings %1, if you connected them there.").arg(accounts.names(way.also))
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.2
                    }
                }
                Button {
                    id: go
                    objectName: "accountConnect-" + way.modelData.at
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    busy: People.connecting === way.modelData.at
                    enabled: People.connecting.length === 0
                    text: qsTr("Connect")
                    trailingIconName: "arrow-up-right"
                    Accessible.name: qsTr("Connect %1").arg(way.site)
                    Accessible.description: qsTr("Opens in your browser")
                    onClicked: accounts.connectTo(way.modelData.at)
                }
            }
        }
    }
    Label {
        visible: accounts.waiting.length > 0 || accounts.problem.length > 0
        width: parent.width
        text: accounts.problem.length > 0 ? accounts.problem : qsTr("Finish in your browser.")
        color: accounts.problem.length > 0 ? Theme.danger : Theme.text
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
    Label {
        visible: accounts.rows.length === 0 && accounts.ways.length === 0
        width: parent.width
        text: qsTr("There is nothing to connect at the moment.")
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    LazyDialog {
        id: sure
        dialog: InstanceConfirm { objectName: "accountDropDialog" }
    }
}
