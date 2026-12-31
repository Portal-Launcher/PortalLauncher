import QtQuick
import Portal
import Portal.Backend
import "SettingsLayout.js" as Layout
import "SettingsSections.js" as SettingsSections

// Settings. This file is only the frame: the title, and a place-holder that
// stands in while the real page (SettingsBody) is built in the background. The
// first frame after opening therefore costs next to nothing, and the page fills
// in while the shell fades it up.
FocusScope {
    id: page

    signal navigate(string page, var args)
    // Escape with no search to clear: the shell goes back to where Settings was opened from.
    signal backRequested()

    // Where arrive() last led: a section key, or text for the search field.
    property string section: ""
    property string query: ""
    // One row of that section, by the name its pane knows it under: the page stops there.
    property string row: ""

    // Scripted lab runs poke backend state through this. The launcher never sets it.
    property var labCommand: null

    readonly property bool ready: body.status === Loader.Ready
    // Letters typed before the body exists; they open the search once it does.
    property string typedEarly: ""

    // A link from somewhere else in Portal. It leads there however the page was left: scrolled away,
    // with a search, or with the same link followed before.
    function arrive(section, query, row) {
        page.section = section
        page.query = query
        page.row = row
        if (body.item)
            body.item.arrive()
    }

    function focusSearch() {
        if (body.item)
            body.item.focusSearch()
    }

    // LB and RB on a controller: the section before or after the one in view.
    function padShoulder(step) {
        return body.item ? body.item.padShoulder(step) : false
    }

    // For scripted runs: scroll position, keyboard focus and section heights.
    function probe() {
        return body.item ? body.item.probe() : { ready: false }
    }

    Component.onCompleted: body.setSource("SettingsBody.qml", { host: page })

    // Opening the page puts the keyboard on it, so typing starts a search.
    onVisibleChanged: {
        if (!visible)
            return
        if (body.item)
            body.item.forceActiveFocus()
        else
            forceActiveFocus()
    }

    Keys.onPressed: event => {
        if (!ready && event.text.length === 1 && event.text.charCodeAt(0) > 32 && event.text.charCodeAt(0) !== 127 && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
            typedEarly += event.text
            event.accepted = true
        }
    }

    Label {
        x: Layout.gutter
        y: 20
        text: qsTr("Settings")
        role: "display"
    }

    Loader {
        id: body
        anchors.fill: parent
        asynchronous: true
        // It is built piece by piece in here, and its first pieces would show between the blocks below.
        opacity: page.ready ? 1 : 0
        onLoaded: {
            item.navigate.connect(page.navigate)
            item.backRequested.connect(page.backRequested)
            if (page.typedEarly.length > 0)
                item.startSearch(page.typedEarly)
            else if (page.activeFocus)
                item.forceActiveFocus()
            page.typedEarly = ""
        }
    }

    // Plain blocks where the search field, the section list and the first cards
    // will be, until the body arrives. Nothing here moves or is measured.
    Item {
        anchors.fill: parent
        visible: !page.ready

        Rectangle {
            x: Layout.gutter
            y: 86
            width: Layout.railWidth(page.width)
            height: Theme.controlHeight
            radius: Theme.radius
            color: Theme.raised
        }
        // In the groups the list has them in.
        Repeater {
            id: names
            readonly property var sections: SettingsSections.all().filter(s => s.key !== "performance" || Runtime.available === true)
            readonly property var starts: sections.map((s, i) => i).filter(i => i > 0 && sections[i].group !== sections[i - 1].group)
            readonly property var rows: Layout.railRows(Layout.railRoom(page.height), sections.length, starts.length)
            model: sections.length

            Rectangle {
                required property int index

                x: Layout.gutter + 35
                y: 136 + index * names.rows.height + names.starts.filter(first => index >= first).length * names.rows.gap + (names.rows.height - height) / 2
                width: 70 + (index * 29) % 60
                height: 12
                radius: Theme.radiusSm
                color: Theme.raised
            }
        }
        Rectangle {
            x: Layout.columnX(page.width)
            y: 96
            width: Layout.columnWidth(page.width)
            height: Math.max(0, page.height - 96 - 28)
            radius: Theme.radius
            color: Theme.surface
        }
    }
}
