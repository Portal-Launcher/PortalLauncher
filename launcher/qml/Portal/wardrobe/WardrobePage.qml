import QtQuick
import Portal
import Portal.Backend
import Portal.Skin
import "../Format.js" as Format

// Skins: the figure on its stage, the saved skins and outfits beside it, and
// the editor that takes the page over while a skin is being painted.
Item {
    id: page

    property string mode: "browse"       // browse, edit
    property string tab: "skins"         // skins, outfits
    property string selectedId: ""       // the saved skin on the stage, "" for the account's own
    property bool lookSlim: false        // arm style and cape the stage shows for it
    property string lookCapeId: ""
    property string failedId: ""         // the skin whose last wear request failed
    property string applyingOutfitId: ""
    property var problems: []            // [{ name, reason }] files that were refused
    property bool dropPreview: false     // lab: shows the drop target without a real drag

    readonly property int gutter: 28
    readonly property int gap: 24
    readonly property bool tight: height < 660
    readonly property int headerHeight: tight ? 66 : 80
    readonly property real stageColumn: Math.round(Math.max(300, Math.min(470, (width - gutter * 2 - gap) * 0.4)))
    readonly property real shelfX: gutter + stageColumn + gap
    readonly property real shelfWidth: Math.max(160, width - shelfX - gutter)

    readonly property var skin: Wardrobe.skinById(selectedId)
    readonly property var lookCape: skin ? Wardrobe.capeById(lookCapeId) : Wardrobe.capeById(Wardrobe.current.capeId)
    readonly property bool sameSkinWorn: skin !== null && Wardrobe.current.skinId === skin.skinId && String(Wardrobe.current.file) === String(skin.file)
    readonly property bool worn: sameSkinWorn && Wardrobe.current.slim === lookSlim && Wardrobe.current.capeId === lookCapeId
    readonly property string wearState: {
        if (!skin) {
            if (Wardrobe.loading)
                return "loading"
            if (!Wardrobe.signedIn)
                return "signedOut"
            return String(Wardrobe.current.file) !== "" ? "unsaved" : "none"
        }
        if (!Wardrobe.signedIn)
            return "signedOut"
        if (Wardrobe.loading)
            return "loading"
        if (Wardrobe.applying)
            return Wardrobe.applyingSkinId === skin.skinId ? "busy" : "blocked"
        if (failedId === skin.skinId && Wardrobe.applyError !== "")
            return "failed"
        return worn ? "done" : "idle"
    }
    readonly property var shownSkins: {
        const words = search.text.trim().toLowerCase()
        if (words.length === 0)
            return Wardrobe.skins
        return Wardrobe.skins.filter(s => s.name.toLowerCase().indexOf(words) >= 0)
    }
    readonly property bool dialogOpen: nameDialog.opened || deleteDialog.opened || unsavedDialog.opened || playerDialog.opened
                                       || linkDialog.opened || launchDialog.opened

    function focusSearch() {
        if (mode !== "browse")
            return
        tab = "skins"
        search.forceActiveFocus()
        search.selectAll()
    }

    function select(skinId) {
        const s = Wardrobe.skinById(skinId)
        if (!s) {
            selectedId = ""
            return
        }
        lookSlim = s.slim
        lookCapeId = s.capeId
        selectedId = skinId
    }

    // What the account wears if that is saved here, otherwise the newest skin.
    function selectDefault() {
        if (Wardrobe.loading) {
            selectedId = ""
            return
        }
        const mine = Wardrobe.current.skinId
        if (mine !== "" && Wardrobe.skinById(mine)) {
            select(mine)
            lookSlim = Wardrobe.current.slim
            lookCapeId = Wardrobe.current.capeId
        } else if (String(Wardrobe.current.file) === "" && Wardrobe.skins.length > 0) {
            select(Wardrobe.skins[0].skinId)
        } else {
            selectedId = ""
        }
    }

    function wear() {
        if (!skin || Wardrobe.applying || !Wardrobe.signedIn)
            return
        failedId = ""
        applyingOutfitId = ""
        Wardrobe.wear(skin.skinId, lookSlim, lookCapeId)
    }

    function wearOutfit(outfit) {
        if (Wardrobe.applying)
            return
        const s = Wardrobe.skinById(outfit.skinId)
        if (!s)
            return
        selectedId = s.skinId
        lookSlim = outfit.slim
        lookCapeId = outfit.capeId
        if (!Wardrobe.signedIn) {
            App.toast("info", qsTr("Sign in to wear outfits"), qsTr("The outfit is on the stage so you can look at it."))
            return
        }
        failedId = ""
        applyingOutfitId = outfit.outfitId
        Wardrobe.wearOutfit(outfit.outfitId)
    }

    function addFile(file) {
        Wardrobe.addFromFile(file)
    }

    function showSkinMenu(target, item, x, y) {
        select(target.skinId)
        skinMenu.skin = target
        skinMenu.popup(item, x, y)
    }

    function edit(target) {
        if (!target)
            return
        select(target.skinId)
        if (!editor.load(target)) {
            App.toast("error", qsTr("%1 could not be opened").arg(target.name), editor.document.error)
            return
        }
        Wardrobe.holdEdit(target.skinId, editor.document)
        mode = "edit"
        editor.forceActiveFocus()
    }

    function saveEdits() {
        if (!editor.skin)
            return false
        if (!Wardrobe.saveEdited(editor.skin.skinId, editor.document)) {
            App.toast("error", qsTr("%1 was not saved").arg(editor.skin.name), editor.document.error)
            return false
        }
        editor.skin = Wardrobe.skinById(editor.skin.skinId)
        lookSlim = editor.skin.slim
        App.toast("success", qsTr("Saved %1").arg(editor.skin.name), page.worn ? "" : qsTr("Press Wear this skin to put the new version on your account."))
        return true
    }

    function leaveEditor(force) {
        if (editor.modified && !force) {
            unsavedDialog.open()
            return
        }
        Wardrobe.releaseEdit()
        mode = "browse"
        shelf.focusQuietly()
    }

    function askName(purpose, title, confirm, initial, subject) {
        nameDialog.purpose = purpose
        nameDialog.subject = subject || null
        nameDialog.title = title
        nameDialog.confirmText = confirm
        nameDialog.ask(initial)
    }

    function dismissProblems() {
        problems = []
    }

    // What a scripted run can ask the page about itself.
    function probe() {
        return {
            mode: mode,
            tab: tab,
            selected: selectedId,
            skins: Wardrobe.skins.length,
            hasUnsavedEdits: Wardrobe.hasUnsavedEdits,
            unsavedSkinName: Wardrobe.unsavedSkinName,
            focusItem: String(Window.window ? Window.window.activeFocusItem : ""),
            pageFocus: activeFocus,
            stageResting: stage.view.resting,
            stageYaw: stage.view.yaw,
            stagePitch: stage.view.pitch,
            stageDrawing: stage.view.animating,
            // What the real backend holds and the last request its test double was handed (null with the lab's fake).
            backend: typeof Wardrobe.lab === "function" ? Wardrobe.lab({ op: "state" }) : null,
            lastWear: typeof Wardrobe.lab === "function" ? Wardrobe.lab({ op: "lastWear" }) : null,
            signedIn: Wardrobe.signedIn,
            loading: Wardrobe.loading,
            current: Wardrobe.current.skinId,
            applying: Wardrobe.applying,
            applyError: Wardrobe.applyError,
            outfits: Wardrobe.outfits.length,
            capes: Wardrobe.capes.length
        }
    }

    // Scripted runs reach the page and the fake backend through this.
    function lab(c) {
        switch (c.op) {
        case "focusStage": stage.forceActiveFocus(); break
        case "saveUnsaved": Wardrobe.saveUnsavedEdits(); break
        case "discardUnsaved": Wardrobe.discardUnsavedEdits(); break
        case "select": select(c.skinId); break
        case "tab": tab = c.name; break
        case "edit": edit(Wardrobe.skinById(c.skinId || selectedId)); break
        case "browse": leaveEditor(true); break
        case "drop": addFile(String(c.file).indexOf(":") > 0 ? c.file : Wardrobe.skinDir + c.file); break
        case "dropPreview": dropPreview = c.on !== false; break
        case "pose": stage.pose = c.name; break
        case "turntable": stage.turntable = c.on !== false; break
        case "layer": stage[c.name] = c.on !== false; break
        case "view": c.reset ? stage.view.resetView() : stage.view.turnTo(c.yaw || 0, c.pitch || 0); break
        case "tool": editor.tool = c.name; break
        case "brush": editor.brush = c.size; break
        case "paintOn": editor.surface = c.name; break
        case "mirror": editor.document.mirror = c.on !== false; break
        case "parts": editor.showParts = c.on !== false; break
        case "color": editor.colors.setColor(Qt.color(c.hex)); break
        case "editorView": editor.modelView.turnTo(c.yaw || 0, c.pitch || 0); break
        case "editorTurntable": editor.modelView.turntable = c.on !== false; break
        case "loading":
            // The backend owns this state, and both the fake and the real one answer the same lab command.
            Wardrobe.lab(c)
            selectDefault()
            break
        case "dialog":
            if (c.name === "player")
                playerDialog.open()
            else if (c.name === "link")
                linkDialog.open()
            else if (c.name === "launch")
                launchDialog.show(Wardrobe.outfitById(c.outfitId))
            else if (c.name === "delete")
                deleteDialog.show(Wardrobe.skinById(c.skinId || selectedId))
            break
        default: {
            const answer = Wardrobe.lab(c)
            if (c.op === "dataset" || c.op === "signedIn")
                selectDefault()
            return answer
        }
        }
    }

    Component.onCompleted: {
        // The lab's fake backend borrows a document to check files. The real one checks them itself.
        if (Wardrobe.inspector !== undefined)
            Wardrobe.inspector = inspector
        selectDefault()
    }

    SkinDocument {
        id: inspector
    }

    Connections {
        target: Wardrobe

        function onWearSucceeded(skin) {
            page.failedId = ""
            if (page.mode === "browse" && page.selectedId === skin.skinId)
                stage.greet()
        }
        function onWearFailed(skin, reason) {
            page.failedId = skin.skinId
            if (page.selectedId !== skin.skinId || page.mode !== "browse")
                App.toast("error", qsTr("%1 was not put on").arg(skin.name), reason)
        }
        function onSkinAdded(skin) {
            page.tab = "skins"
            search.clear()
            page.select(skin.skinId)
            Qt.callLater(shelf.reveal, skin.skinId)
        }
        function onAddFailed(what, reason) {
            if (linkDialog.opened)
                return
            page.problems = page.problems.concat([{ name: what, reason: reason }]).slice(-4)
            problemTimer.restart()
        }
        function onFileChosen(purpose, file) {
            if (purpose === "add") {
                page.addFile(file)
            } else if (purpose === "replace" && page.mode === "edit") {
                if (!editor.replaceTexture(file))
                    App.toast("error", qsTr("The texture was not replaced"), editor.document.error)
            }
        }
        function onExported(skin, path) {
            App.toast("success", qsTr("Exported %1").arg(skin.name), path)
        }
        function onSkinsChanged() {
            if (page.selectedId !== "" && !Wardrobe.skinById(page.selectedId))
                page.selectDefault()
        }
        function onLoadingChanged() {
            if (!Wardrobe.loading && page.selectedId === "")
                page.selectDefault()
        }
        // The shell resolved unsaved edits before the app quits.
        function onEditSaved(skin) {
            if (page.mode !== "edit")
                return
            editor.skin = skin
            page.lookSlim = skin.slim
        }
        function onEditsDiscarded() {
            if (page.mode === "edit")
                page.leaveEditor(true)
        }
    }

    Timer {
        id: problemTimer
        interval: 12000
        onTriggered: page.dismissProblems()
    }

    // The head follows the pointer wherever it is on the page.
    HoverHandler {
        id: gaze
        enabled: page.mode === "browse"
        onPointChanged: stage.view.lookTarget = stage.view.mapFromItem(page, point.position)
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.window
    }

    // Browsing: stage and details on the left, skins and outfits on the right
    Item {
        id: browse
        anchors.fill: parent
        visible: page.mode === "browse"

        Label {
            id: title
            x: page.gutter
            y: page.tight ? 16 : 24
            text: qsTr("Wardrobe")
            role: "display"
        }
        // Left: the stage, and under it the details of what is on it
        SkinStage {
            id: stage
            objectName: "wardrobeStage"
            x: page.gutter
            y: page.headerHeight
            width: page.stageColumn
            height: details.y - y - (page.tight ? 12 : 18)
            skinFile: page.skin ? page.skin.file : Wardrobe.loading ? "" : Wardrobe.current.file
            capeFile: page.lookCape ? page.lookCape.file : ""
            slim: page.skin ? page.lookSlim : Wardrobe.current.slim
            title: page.skin ? page.skin.name : ""
            worn: page.worn || (!page.skin && page.wearState === "unsaved")
            busy: page.wearState === "loading" && !page.skin
            looking: gaze.hovered && !Theme.reduceMotion
            compact: page.tight
        }

        SkinDetails {
            id: details
            x: page.gutter
            y: parent.height - implicitHeight - (page.tight ? 18 : 26)
            width: page.stageColumn
            compact: page.tight
            skin: page.skin
            slim: page.skin ? page.lookSlim : Wardrobe.current.slim
            capeId: page.lookCapeId
            wearState: page.wearState
            // The skin is already on the account and only its arms or cape were changed here.
            wearLabel: page.sameSkinWorn ? qsTr("Apply this change") : qsTr("Wear this skin")
            onArmStylePicked: slim => {
                page.lookSlim = slim
                Wardrobe.setArmStyle(page.selectedId, slim)
            }
            onCapePicked: capeId => {
                page.lookCapeId = capeId
                Wardrobe.setCape(page.selectedId, capeId)
            }
            onWearRequested: page.wear()
            onEditRequested: page.edit(page.skin)
            onMenuRequested: (item, x, y) => page.showSkinMenu(page.skin, item, x, y)
            onSaveCurrentRequested: {
                const saved = Wardrobe.addCurrent()
                if (saved)
                    page.select(saved.skinId)
            }
            onSignInRequested: Wardrobe.signIn()
        }

        // Right: skins and outfits
        Segmented {
            id: tabs
            objectName: "wardrobeTabs"
            x: page.shelfX
            y: page.headerHeight - 46
            value: page.tab
            options: [
                { value: "skins", label: qsTr("Skins"), count: Wardrobe.skins.length },
                { value: "outfits", label: qsTr("Outfits"), count: Wardrobe.outfits.length }
            ]
            onPicked: v => {
                page.tab = v
                value = Qt.binding(() => page.tab)
            }
        }

        Row {
            x: page.shelfX + page.shelfWidth - width
            y: tabs.y
            height: Theme.controlHeight
            spacing: 8

            SearchField {
                id: search
                objectName: "skinSearch"
                visible: page.tab === "skins" && Wardrobe.skins.length > 0
                width: page.shelfWidth < 520 ? 150 : 200
                placeholderText: qsTr("Filter skins")

                // Esc empties the filter before it does anything else.
                Shortcut {
                    enabled: search.activeFocus && search.text.length > 0
                    sequence: "Escape"
                    onActivated: search.text = ""
                }

                Keys.onDownPressed: {
                    shelf.list.forceActiveFocus()
                    shelf.moveSelection(0)
                }
            }
            Button {
                id: addButton
                objectName: "addSkinButton"
                visible: page.tab === "skins"
                iconName: "plus"
                text: qsTr("Add skin")
                onClicked: addMenu.popup(addButton, addButton.width - 230, addButton.height + 6)

                Menu {
                    id: addMenu

                    MenuItem {
                        objectName: "addFromFile"
                        text: qsTr("From a file")
                        iconName: "file-image"
                        onTriggered: Wardrobe.chooseFile("add")
                    }
                    MenuItem {
                        objectName: "addFromPlayer"
                        text: qsTr("From a player name")
                        iconName: "user-search"
                        onTriggered: playerDialog.open()
                    }
                    MenuItem {
                        objectName: "addFromLink"
                        text: qsTr("From a link")
                        iconName: "link"
                        onTriggered: linkDialog.open()
                    }
                    MenuSeparator {}
                    MenuItem {
                        text: qsTr("Save the skin I am wearing")
                        iconName: "user-round"
                        enabled: Wardrobe.signedIn && !Wardrobe.loading && String(Wardrobe.current.file) !== ""
                                 && !Wardrobe.skinById(Wardrobe.current.skinId)
                        onTriggered: {
                            const saved = Wardrobe.addCurrent()
                            if (saved)
                                page.select(saved.skinId)
                        }
                    }
                }
            }
            Button {
                objectName: "newOutfitButton"
                visible: page.tab === "outfits"
                enabled: page.skin !== null
                iconName: "bookmark-plus"
                text: qsTr("Save this look")
                tip: page.skin ? qsTr("Keep the skin, arm style and cape on the stage as an outfit") : ""
                onClicked: page.askName("outfit", qsTr("Name this outfit"), qsTr("Save outfit"), page.skin.name, page.skin)
            }
        }

        // Starts a little above the stage: the lists keep that much clear at their
        // top so a card can lift on hover, and the first row still lines up with the stage.
        Item {
            id: shelfArea
            x: page.shelfX
            y: page.headerHeight - 8
            width: page.shelfWidth
            height: parent.height - y

            // Files that were refused, said plainly
            Rectangle {
                id: problemBar
                objectName: "problemBar"
                y: 8
                width: parent.width
                height: visible ? problemColumn.implicitHeight + 24 : 0
                visible: page.problems.length > 0 && page.tab === "skins"
                radius: Theme.radiusLg
                color: Theme.alpha(Theme.danger, Theme.dark ? 0.1 : 0.07)
                border.width: 1
                border.color: Theme.alpha(Theme.danger, 0.4)

                Accessible.role: Accessible.AlertMessage
                Accessible.name: page.problems.length > 0 ? qsTr("%1 was not added. %2").arg(page.problems[0].name).arg(page.problems[0].reason) : ""

                Icon {
                    x: 14
                    y: 13
                    name: "circle-alert"
                    size: 16
                    color: Theme.danger
                }
                Column {
                    id: problemColumn
                    x: 40
                    y: 12
                    width: parent.width - 40 - 44
                    spacing: 8

                    Repeater {
                        model: page.problems

                        Column {
                            required property var modelData
                            width: problemColumn.width
                            spacing: 2

                            Label {
                                width: parent.width
                                text: qsTr("%1 was not added").arg(parent.modelData.name)
                                role: "strong"
                                elide: Text.ElideMiddle
                            }
                            Label {
                                width: parent.width
                                text: parent.modelData.reason
                                role: "small"
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                            }
                        }
                    }
                }
                IconButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    y: 6
                    extent: 28
                    iconName: "x"
                    iconSize: 14
                    tip: qsTr("Dismiss")
                    onClicked: page.dismissProblems()
                }
            }

            SkinShelf {
                id: shelf
                y: problemBar.visible ? problemBar.y + problemBar.height : 0
                width: parent.width
                height: parent.height - y
                visible: page.tab === "skins" && page.shownSkins.length > 0
                skins: page.shownSkins
                selectedId: page.selectedId
                menuSkinId: skinMenu.opened && skinMenu.skin ? skinMenu.skin.skinId : ""
                onPicked: skin => page.select(skin.skinId)
                onWearRequested: skin => {
                    page.select(skin.skinId)
                    page.wear()
                }
                onMenuRequested: (skin, item, x, y) => page.showSkinMenu(skin, item, x, y)
                onRenameRequested: skin => page.askName("rename", qsTr("Rename skin"), qsTr("Rename"), skin.name, skin)
                onDeleteRequested: skin => deleteDialog.show(skin)
            }

            EmptyWardrobe {
                objectName: "noSkins"
                y: problemBar.visible ? problemBar.y + problemBar.height : 0
                width: parent.width
                height: parent.height - y - 28
                visible: page.tab === "skins" && Wardrobe.skins.length === 0
                title: qsTr("No saved skins yet")
                detail: qsTr("Keep the skins you like here and switch between them in one click. Add a PNG, look up a player, or drop a skin file anywhere on this page.")

                Button {
                    variant: page.wearState === "unsaved" ? "secondary" : "primary"
                    iconName: "file-image"
                    text: qsTr("Add from a file")
                    onClicked: Wardrobe.chooseFile("add")
                }
                Button {
                    iconName: "user-search"
                    text: qsTr("Look up a player")
                    onClicked: playerDialog.open()
                }
            }

            EmptyState {
                width: parent.width
                height: parent.height - 28
                visible: page.tab === "skins" && Wardrobe.skins.length > 0 && page.shownSkins.length === 0
                iconName: "search-x"
                title: qsTr("No skin is called \"%1\"").arg(search.text.trim())
                detail: qsTr("The filter looks at skin names only.")

                Button {
                    iconName: "x"
                    text: qsTr("Clear the filter")
                    onClicked: search.clear()
                }
            }

            OutfitShelf {
                id: outfitShelf
                anchors.fill: parent
                visible: page.tab === "outfits" && Wardrobe.outfits.length > 0
                outfits: Wardrobe.outfits
                applyingId: page.applyingOutfitId
                menuOutfitId: outfitMenu.opened && outfitMenu.outfit ? outfitMenu.outfit.outfitId : ""
                onWearRequested: outfit => page.wearOutfit(outfit)
                onMenuRequested: (outfit, item, x, y) => {
                    outfitMenu.outfit = outfit
                    outfitMenu.popup(item, x, y)
                }
            }

            EmptyState {
                objectName: "noOutfits"
                width: parent.width
                height: parent.height - 28
                visible: page.tab === "outfits" && Wardrobe.outfits.length === 0
                iconName: "bookmark-plus"
                title: qsTr("No outfits yet")
                detail: Wardrobe.canTieOutfits !== false
                        ? qsTr("An outfit remembers a skin together with its arm style and cape. Wear one in a click, or tie it to an instance so it goes on when that instance launches.")
                        : qsTr("An outfit remembers a skin together with its arm style and cape, so you can put the whole look on in a click.")

                Button {
                    variant: "primary"
                    enabled: page.skin !== null
                    iconName: "bookmark-plus"
                    text: qsTr("Save this look as an outfit")
                    onClicked: page.askName("outfit", qsTr("Name this outfit"), qsTr("Save outfit"), page.skin.name, page.skin)
                }
            }
        }
    }

    // Editing takes over the whole page
    SkinEditor {
        id: editor
        objectName: "skinEditor"
        anchors.fill: parent
        visible: page.mode === "edit"
        blocked: page.dialogOpen
        onCloseRequested: page.leaveEditor(false)
        onSaveRequested: page.saveEdits()
        onSaveAsRequested: page.askName("saveAs", qsTr("Save as a new skin"), qsTr("Save"), qsTr("%1 edited").arg(editor.skin ? editor.skin.name : ""), editor.skin)
        onReplaceRequested: Wardrobe.chooseFile("replace")
    }

    // Menus and dialogs
    Menu {
        id: skinMenu

        property var skin: null
        readonly property bool isWorn: skin !== null && Wardrobe.current.skinId === skin.skinId

        MenuItem {
            text: qsTr("Wear")
            iconName: "shirt"
            enabled: Wardrobe.signedIn && !Wardrobe.applying && !Wardrobe.loading
            shortcut: "Enter"
            onTriggered: {
                page.select(skinMenu.skin.skinId)
                page.wear()
            }
        }
        MenuItem {
            objectName: "skinMenuEdit"
            text: qsTr("Edit")
            iconName: "pencil"
            onTriggered: page.edit(skinMenu.skin)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "skinMenuRename"
            text: qsTr("Rename")
            iconName: "pen-line"
            shortcut: "F2"
            onTriggered: page.askName("rename", qsTr("Rename skin"), qsTr("Rename"), skinMenu.skin.name, skinMenu.skin)
        }
        MenuItem {
            objectName: "skinMenuDuplicate"
            text: qsTr("Duplicate")
            iconName: "copy"
            onTriggered: Wardrobe.duplicate(skinMenu.skin.skinId)
        }
        MenuItem {
            text: qsTr("Save as an outfit")
            iconName: "bookmark-plus"
            onTriggered: page.askName("outfit", qsTr("Name this outfit"), qsTr("Save outfit"), skinMenu.skin.name, skinMenu.skin)
        }
        MenuItem {
            objectName: "skinMenuExport"
            text: qsTr("Export PNG")
            iconName: "download"
            onTriggered: Wardrobe.exportSkin(skinMenu.skin.skinId)
        }
        MenuSeparator {}
        MenuItem {
            objectName: "skinMenuDelete"
            text: qsTr("Delete")
            iconName: "trash-2"
            destructive: true
            shortcut: "Del"
            onTriggered: deleteDialog.show(skinMenu.skin)
        }
    }

    Menu {
        id: outfitMenu

        property var outfit: null

        MenuItem {
            text: qsTr("Wear")
            iconName: "shirt"
            enabled: Wardrobe.signedIn && !Wardrobe.applying && !Wardrobe.loading
            onTriggered: page.wearOutfit(outfitMenu.outfit)
        }
        MenuItem {
            objectName: "outfitMenuLaunch"
            visible: Wardrobe.canTieOutfits !== false
            text: qsTr("Wear when an instance launches")
            iconName: "play"
            onTriggered: launchDialog.show(outfitMenu.outfit)
        }
        MenuItem {
            text: qsTr("Rename")
            iconName: "pen-line"
            onTriggered: page.askName("renameOutfit", qsTr("Rename outfit"), qsTr("Rename"), outfitMenu.outfit.name, outfitMenu.outfit)
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Delete")
            iconName: "trash-2"
            destructive: true
            onTriggered: {
                const gone = outfitMenu.outfit
                Wardrobe.removeOutfit(gone.outfitId)
                App.toast("info", qsTr("Deleted the outfit %1").arg(gone.name), qsTr("Its skin is still in your wardrobe."))
            }
        }
    }

    NameDialog {
        id: nameDialog

        property string purpose: ""
        property var subject: null

        onSubmitted: name => {
            if (purpose === "rename") {
                const was = subject.skinId
                const onStage = page.selectedId === was
                const renamed = Wardrobe.rename(was, name)
                // The list changed under the stage while renaming, so what was on it has to be put back.
                if (renamed && onStage)
                    page.select(renamed.skinId)
            } else if (purpose === "renameOutfit") {
                Wardrobe.renameOutfit(subject.outfitId, name)
            } else if (purpose === "outfit") {
                const own = subject.skinId === page.selectedId
                Wardrobe.saveOutfit(name, subject.skinId, own ? page.lookSlim : subject.slim, own ? page.lookCapeId : subject.capeId)
                page.tab = "outfits"
            } else if (purpose === "saveAs") {
                const made = Wardrobe.saveAsNew(editor.document, name)
                if (!made) {
                    App.toast("error", qsTr("%1 was not saved").arg(name), editor.document.error)
                    return
                }
                page.leaveEditor(true)
            }
        }
    }

    Dialog {
        id: deleteDialog

        property var skin: null
        readonly property int outfitCount: skin ? Wardrobe.outfits.filter(o => o.skinId === skin.skinId).length : 0
        readonly property bool isWorn: skin !== null && Wardrobe.current.skinId === skin.skinId && Wardrobe.accountSkinStays === true

        function show(target) {
            if (!target)
                return
            skin = target
            open()
        }

        title: skin ? qsTr("Delete %1?").arg(skin.name) : ""
        subtitle: {
            const lines = []
            if (isWorn)
                return qsTr("This skin is on your account right now. Wear another skin first, then delete this one.")
            if (skin && Wardrobe.current.skinId === skin.skinId)
                lines.push(qsTr("Your account keeps wearing it until you wear something else."))
            if (outfitCount > 0)
                lines.push(Format.count(outfitCount, qsTr("1 outfit uses this skin and is deleted with it."), qsTr("%1 outfits use this skin and are deleted with it.")))
            lines.push(qsTr("The skin file is removed from this PC."))
            return lines.join(" ")
        }

        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: deleteDialog.close()
            },
            Button {
                objectName: "deleteConfirm"
                variant: "danger"
                enabled: !deleteDialog.isWorn
                text: qsTr("Delete")
                onClicked: {
                    Wardrobe.remove(deleteDialog.skin.skinId)
                    deleteDialog.close()
                }
            }
        ]
    }

    Dialog {
        id: unsavedDialog
        objectName: "unsavedDialog"

        title: editor.skin ? qsTr("Save your changes to %1?").arg(editor.skin.name) : ""
        subtitle: qsTr("You painted on this skin and have not saved it. Leaving now throws the changes away.")

        actions: [
            Button {
                objectName: "unsavedDiscard"
                variant: "ghost"
                text: qsTr("Throw away")
                onClicked: {
                    unsavedDialog.close()
                    page.leaveEditor(true)
                }
            },
            Button {
                text: qsTr("Keep editing")
                onClicked: unsavedDialog.close()
            },
            Button {
                objectName: "unsavedSave"
                variant: "primary"
                text: qsTr("Save")
                onClicked: {
                    unsavedDialog.close()
                    if (page.saveEdits())
                        page.leaveEditor(true)
                }
            }
        ]
    }

    AddPlayerDialog {
        id: playerDialog
    }

    AddLinkDialog {
        id: linkDialog
    }

    OutfitLaunchDialog {
        id: launchDialog
    }

    // Dropping PNG files anywhere on the page adds them.
    DropArea {
        id: drop
        anchors.fill: parent
        enabled: page.mode === "browse"
        keys: ["text/uri-list"]
        onDropped: event => {
            for (const url of event.urls)
                page.addFile(url)
            event.accept(Qt.CopyAction)
        }
    }

    Rectangle {
        objectName: "dropTarget"
        anchors.fill: parent
        anchors.margins: 12
        radius: Theme.radiusXl
        color: Theme.alpha(Theme.window, 0.9)
        border.width: 2
        border.color: Theme.accent
        opacity: (drop.containsDrag || page.dropPreview) && page.mode === "browse" ? 1 : 0
        visible: opacity > 0

        Behavior on opacity {
            NumberAnimation { duration: Theme.fast }
        }

        Column {
            anchors.centerIn: parent
            spacing: 10

            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                name: "image-up"
                size: 34
                color: Theme.accentText
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Drop to add to your wardrobe")
                role: "heading"
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Skin PNG files, 64 by 64 pixels")
                color: Theme.textMuted
            }
        }
    }
}
