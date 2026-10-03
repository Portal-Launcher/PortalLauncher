import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "../Format.js" as Format

// Ctrl+K: type to find an instance, a page or an action, Enter to run it.
T.Popup {
    id: commander

    signal navigate(string page)
    signal openInstance(var instance)

    property var results: []
    property real listHeight: 0

    readonly property var commands: [
        { title: qsTr("New instance"), hint: qsTr("Create from scratch"), icon: "plus", keys: "Ctrl N", run: () => App.openLegacy("create") },
        { title: qsTr("Browse modpacks"), hint: qsTr("Modrinth, CurseForge and more"), icon: "compass", keys: "", run: () => available("discover") ? commander.navigate("discover") : App.openLegacy("browse") },
        { title: qsTr("Import a file or link"), hint: qsTr(".mrpack, .zip, share code"), icon: "download", keys: "", run: () => App.openLegacy("import") },
        { title: qsTr("Join a friend's shared pack"), hint: "", icon: "users", keys: "", run: () => App.openLegacy("join") },
        { title: qsTr("Change skin"), hint: qsTr("Open the wardrobe"), icon: "shirt", keys: available("wardrobe") ? "Ctrl 4" : "", run: () => available("wardrobe") ? commander.navigate("wardrobe") : App.openLegacy("skins") },
        { title: qsTr("Go to Home"), hint: "", icon: "house", keys: "Ctrl 1", page: "home", run: () => commander.navigate("home") },
        { title: qsTr("Go to Library"), hint: "", icon: "library-big", keys: "Ctrl 2", page: "library", run: () => commander.navigate("library") },
        { title: qsTr("Go to Friends"), hint: "", icon: "users", keys: "Ctrl 5", page: "friends", run: () => commander.navigate("friends") },
        { title: qsTr("Settings"), hint: "", icon: "settings", keys: "Ctrl ,", run: () => commander.navigate("settings") },
        { title: Theme.dark ? qsTr("Switch to light appearance") : qsTr("Switch to dark appearance"), hint: "", icon: Theme.dark ? "sun" : "moon", keys: "", run: () => Theme.dark = !Theme.dark },
        { title: qsTr("Open the instances folder"), hint: "", icon: "folder-open", keys: "", run: () => App.openLegacy("instancesFolder") },
        { title: qsTr("Check for launcher updates"), hint: "", icon: "refresh-cw", keys: "", run: () => App.openLegacy("update") }
    ].filter(c => c.page === undefined || available(c.page))

    // Pages without a backend yet (App.pages) are not offered here.
    function available(page) {
        return App.pages.indexOf(page) >= 0
    }

    // Every word typed must appear somewhere; earlier and tighter matches rank higher.
    function score(text, words) {
        const hay = text.toLowerCase()
        let total = 0
        for (const w of words) {
            const at = hay.indexOf(w)
            if (at < 0)
                return -1
            total += at === 0 ? 3 : hay.charAt(at - 1) === " " ? 2 : 1
        }
        return total
    }

    function refresh() {
        const words = input.text.toLowerCase().split(/\s+/).filter(w => w.length > 0)
        const out = []
        const instances = Library.all.slice().sort((a, b) => b.lastPlayed - a.lastPlayed)
        const found = []
        for (const inst of instances) {
            const s = words.length === 0 ? 0 : score(inst.name + " " + inst.mcVersion + " " + inst.loader, words)
            if (s >= 0)
                found.push({ s: s, inst: inst })
        }
        found.sort((a, b) => b.s - a.s)
        const limit = words.length === 0 ? 4 : 7
        for (let i = 0; i < Math.min(limit, found.length); i++) {
            const inst = found[i].inst
            out.push({
                section: words.length === 0 ? qsTr("Jump back in") : qsTr("Instances"),
                title: inst.name,
                hint: inst.mcVersion + "  " + inst.loader + "  " + Format.ago(inst.lastPlayed),
                icon: "",
                image: inst.icon,
                keys: qsTr("Play"),
                run: () => Library.launch(inst),
                alt: () => commander.openInstance(inst)
            })
        }
        for (const c of commands) {
            if (words.length === 0 || score(c.title + " " + c.hint, words) >= 0)
                out.push({ section: qsTr("Actions"), title: c.title, hint: c.hint, icon: c.icon, image: "", keys: c.keys, run: c.run, alt: null })
        }
        let h = 12
        for (let i = 0; i < out.length; i++)
            h += i === 0 || out[i - 1].section !== out[i].section ? 70 : 44
        listHeight = out.length > 0 ? h : 220
        results = out
        list.currentIndex = 0
    }

    function runCurrent(alternate) {
        const r = results[list.currentIndex]
        if (!r)
            return
        close()
        if (alternate && r.alt)
            r.alt()
        else
            r.run()
    }

    parent: T.Overlay.overlay
    readonly property real top: Math.max(48, Math.round(parent.height * 0.14))
    x: Math.round((parent.width - width) / 2)
    y: top
    width: Math.min(620, parent.width - 48)
    implicitHeight: Math.min(63 + listHeight + 41, parent.height - top - 48)
    modal: true
    focus: true
    padding: 0
    closePolicy: T.Popup.CloseOnEscape | T.Popup.CloseOnPressOutside

    onAboutToShow: {
        input.clear()
        refresh()
        input.forceActiveFocus()
    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
            NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.instant }
    }

    T.Overlay.modal: Rectangle {
        color: Theme.scrim

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }
    }

    background: Item {
        RectangularShadow {
            anchors.fill: panel
            offset.y: 24
            radius: panel.radius
            blur: 60
            color: Qt.rgba(0, 0, 0, Theme.dark ? 0.6 : 0.25)
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusXl
            color: Theme.surface
            border.width: 1
            border.color: Theme.lineStrong
        }
    }

    contentItem: Item {
        Icon {
            x: 20
            y: 22
            name: "search"
            size: 18
            color: Theme.textMuted
        }
        TextInput {
            id: input
            objectName: "paletteInput"
            x: 52
            y: 0
            width: parent.width - 72
            height: 62
            verticalAlignment: TextInput.AlignVCenter
            color: Theme.text
            selectionColor: Theme.alpha(Theme.accent, 0.4)
            selectedTextColor: Theme.text
            font.family: Theme.fontUi
            font.pixelSize: 16
            clip: true
            onTextEdited: commander.refresh()

            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Search or run a command")

            Keys.onDownPressed: list.incrementCurrentIndex()
            Keys.onUpPressed: list.decrementCurrentIndex()
            Keys.onReturnPressed: event => commander.runCurrent(event.modifiers & Qt.ControlModifier)
            Keys.onEnterPressed: event => commander.runCurrent(event.modifiers & Qt.ControlModifier)

            Label {
                visible: input.text.length === 0
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Search instances, pages and actions")
                font.pixelSize: 16
                color: Theme.textDim
            }
        }
        Rectangle {
            y: 62
            width: parent.width
            height: 1
            color: Theme.line
        }

        ListView {
            id: list
            y: 63
            width: parent.width
            height: parent.height - 63 - 40
            clip: true
            model: commander.results
            topMargin: 6
            bottomMargin: 6
            highlightMoveDuration: 0
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row

                required property var modelData
                required property int index

                readonly property bool current: ListView.isCurrentItem
                readonly property bool firstOfSection: index === 0 || commander.results[index - 1].section !== modelData.section

                width: list.width
                height: firstOfSection ? 70 : 44

                Label {
                    visible: row.firstOfSection
                    x: 20
                    y: 8
                    text: row.modelData.section
                    role: "meta"
                    color: Theme.textDim
                }

                Rectangle {
                    x: 8
                    y: row.firstOfSection ? 26 : 0
                    width: parent.width - 16
                    height: 44
                    radius: Theme.radius
                    color: row.current ? Theme.hover : "transparent"

                    HoverHandler {
                        onPointChanged: if (hovered) list.currentIndex = row.index
                    }
                    TapHandler {
                        onTapped: {
                            list.currentIndex = row.index
                            commander.runCurrent(false)
                        }
                    }

                    Rectangle {
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: 28
                        height: 28
                        radius: 7
                        color: row.modelData.image !== "" ? Theme.sunken : "transparent"

                        Image {
                            visible: row.modelData.image !== ""
                            anchors.fill: parent
                            anchors.margins: 3
                            source: row.modelData.image
                            sourceSize: Qt.size(48, 48)
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                        }
                        Icon {
                            visible: row.modelData.image === ""
                            anchors.centerIn: parent
                            name: row.modelData.icon
                            size: 16
                            color: row.current ? Theme.text : Theme.textMuted
                        }
                    }
                    Label {
                        id: titleLabel
                        x: 50
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, parent.width - 190)
                        text: row.modelData.title
                        role: "strong"
                    }
                    Label {
                        anchors.left: titleLabel.right
                        anchors.leftMargin: 10
                        anchors.right: keysLabel.left
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.hint
                        role: "small"
                        color: Theme.textDim
                    }
                    Label {
                        id: keysLabel
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.current && row.modelData.image !== "" ? qsTr("Enter to play") : row.modelData.keys
                        role: "meta"
                        color: row.current ? Theme.accentText : Theme.textDim
                    }
                }
            }
        }

        EmptyState {
            visible: commander.results.length === 0
            y: 63
            width: parent.width
            height: parent.height - 63 - 40
            iconName: "search-x"
            title: qsTr("No matches")
            detail: qsTr("Try a different word, or the name of an instance.")
        }

        Rectangle {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 40
            width: parent.width
            height: 1
            color: Theme.line
        }
        Row {
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 13
            x: 20
            spacing: 18

            Repeater {
                model: [
                    { keys: "Up Down", what: qsTr("Move") },
                    { keys: "Enter", what: qsTr("Run") },
                    { keys: "Ctrl Enter", what: qsTr("Open instance page") },
                    { keys: "Esc", what: qsTr("Close") }
                ]

                Row {
                    required property var modelData
                    spacing: 6
                    Label {
                        text: modelData.keys
                        role: "meta"
                        color: Theme.textMuted
                    }
                    Label {
                        text: modelData.what
                        role: "caption"
                        color: Theme.textDim
                    }
                }
            }
        }
    }
}
