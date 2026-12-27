import QtQuick
import Portal
import Portal.Backend
import Portal.Skin
import "../home"
import "Capes.js" as Capes

// Everything somebody has worn: a stage with them on it at the left, their skins, capes and names at the right. A skin
// can be worn or saved to your wardrobe. A cape is only looked at: Minecraft lets nobody wear one they do not own.
// Pressing a skin takes it off again.
Item {
    id: place

    required property var page
    required property var player
    property var looks: []
    property string picked: ""         // the key of the skin on the stage, or "" for what they wear now
    property string cape: ""           // the hash of a cape hung on them to look at

    readonly property bool wide: width >= 860
    readonly property var worn: looks.find(l => l.now) || null
    readonly property var look: looks.find(l => l.key === picked) || worn || (looks.length > 0 ? looks[0] : null)
    readonly property string who: page.name
    readonly property bool own: page.own
    readonly property bool mineToChange: own && page.seenAs === "self"
    readonly property bool canWear: Wardrobe.signedIn && !Wardrobe.applying && look !== null && look.file.length > 0

    // The light goes with the skin that is on the stage.
    readonly property var light: look && look.file.length > 0 && People.light ? People.light(look.file) : ({})
    readonly property color keyLight: light.key ? light.key : page.keyLight

    // How far the page is past the top of this, and how high the page is.
    property real scrolled: 0
    property real roomHigh: 900

    // Where the names begin, for the way here from the first page.
    readonly property real namesAt: lists.y + names.y

    signal changed()

    function show(key) {
        picked = key
        changed()
    }
    // Whether you wear what is on the stage is read from your wardrobe, never remembered here: it holds when the page is
    // read again, after a restart, and when it was on already.
    readonly property bool done: !(own && look && look.now) && look !== null && look.file.length > 0 && Wardrobe.signedIn && !Wardrobe.applying
                                 && Wardrobe.current.skinId.length > 0 && Wardrobe.keptLook(look.file) === Wardrobe.current.skinId && Wardrobe.current.slim === look.slim
    property bool asking: false        // from here, until it is on or was refused
    function wear() {
        asking = true
        if (!Wardrobe.keepLook(look.file, own ? qsTr("My older skin") : qsTr("From %1").arg(who), look.slim, true))
            asking = false
    }
    function keep() {
        const had = Wardrobe.keptLook(look.file).length > 0
        const skin = Wardrobe.keepLook(look.file, own ? qsTr("My older skin") : qsTr("From %1").arg(who), look.slim, false)
        if (skin)
            App.toast("success", had ? qsTr("Already in your wardrobe") : qsTr("Saved to your wardrobe"), skin.name)
    }
    Connections {
        target: Wardrobe
        function onWearSucceeded() { place.asking = false }
        function onWearFailed(skin, reason) {
            if (!place.asking)
                return
            place.asking = false
            App.toast("error", qsTr("The skin was not changed"), reason)
        }
    }

    implicitHeight: wide ? Math.max(stage.height, lists.height) : stage.height + 28 + lists.height

    // ---- The stage

    Item {
        id: stage
        // Beside a long list it stays in view, so a cape picked at the bottom is seen on them.
        y: place.wide ? Math.max(0, Math.min(place.scrolled + Math.min(84, place.roomHigh - height - 24), lists.height - height)) : 0
        width: place.wide ? Math.round(Math.min(440, place.width * 0.38)) : place.width
        // All of it fits under the head and the tabs, buttons included.
        height: place.wide ? Math.max(440, Math.min(600, place.roomHigh - 286)) : Math.max(280, Math.min(460, place.roomHigh - 286))

        // Calm: their own picture, far out of focus and dark, so nothing competes with the clothes.
        Item {
            anchors.fill: parent
            HomeArt {
                anchors.fill: parent
                source: place.page.stagePicture
                radius: Theme.radiusXl
                zoom: 1
                scrim: 0
                side: 0
                soft: true
            }
            Rectangle {
                anchors.fill: parent
                radius: Theme.radiusXl
                gradient: Gradient {
                    GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0.5) }
                    GradientStop { position: 0.55; color: Theme.alpha(Theme.obsidian, 0.42) }
                    GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.88) }
                }
                border.width: 1
                border.color: Theme.onArtRim
            }
        }

        component Stander: SkinView {
            slim: false
            pose: "idle"
            turntable: false
            paused: Theme.reduceMotion || !Window.active || !place.visible
            restAfter: 2500
            attended: standerOver.hovered && Window.active
            interactive: true
            lookEnabled: false
            floor: false
            insetTop: 34
            insetBottom: 24
            yaw: 22
            pitch: 5
            homeYaw: 22
            homePitch: 5
            rimColor: place.keyLight
            glowColor: Theme.mix(Theme.onArt, place.keyLight, 0.4)
            placeholderColor: Theme.mix(Theme.inkPale, Theme.obsidian, 0.6)
            fadeDuration: Theme.reduceMotion ? 0 : 320
            HoverHandler { id: standerOver; cursorShape: Qt.OpenHandCursor }
        }
        Stander {
            id: they
            objectName: "wardrobeFigure"
            // Above the words, or beside them on a stage that is wider than high.
            x: place.wide ? 0 : Math.round(stage.width * 0.4)
            width: stage.width - x
            // As high with a cape as with a skin, whose buttons go meanwhile: they do not grow when one is picked.
            height: stage.height - (place.wide ? Math.max(foot.height, 124) + 8 : 0)
            source: place.look ? place.look.file : ""
            slim: place.look !== null && place.look.slim
            capeSource: People.revision < 0 ? "" : place.cape.length > 0 ? People.cape(place.cape) : place.look && place.look.now && place.player.cape.file ? place.player.cape.file : place.look && place.look.cape ? place.look.cape : ""
        }
        Connections {
            target: place
            // A cape hangs on the back.
            function onCapeChanged() { place.cape.length > 0 || they.showElytra ? they.turnTo(156, 10) : they.resetView() }
        }
        // The same cape as wings.
        Segmented {
            objectName: "wardrobeCapeOrElytra"
            visible: they.capeSource.toString().length > 0
            x: place.wide ? parent.width - width - 12 : 20
            y: place.wide ? 12 : 20
            value: they.showElytra ? "elytra" : "cape"
            options: [{ value: "cape", label: qsTr("Cape") }, { value: "elytra", label: qsTr("Elytra") }]
            onVisibleChanged: if (!visible) they.showElytra = false
            onPicked: way => {
                they.showElytra = way === "elytra"
                they.turnTo(156, 10)
            }
        }
        // Dark under the words, whatever the clothes.
        Rectangle {
            visible: place.wide
            anchors.bottom: parent.bottom
            width: parent.width
            height: foot.height + 70
            radius: Theme.radiusXl
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.alpha(Theme.obsidian, 0) }
                GradientStop { position: 0.5; color: Theme.alpha(Theme.obsidian, 0.78) }
                GradientStop { position: 1; color: Theme.alpha(Theme.obsidian, 0.92) }
            }
        }
        Column {
            id: foot
            x: 20
            width: (place.wide ? parent.width : they.x) - 40
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 20
            spacing: 12

            Column {
                width: parent.width
                spacing: 2
                Label {
                    objectName: "wardrobeTitle"
                    width: parent.width
                    text: place.cape.length > 0 ? place.capeName : !place.look ? "" : place.look.now ? (place.own ? qsTr("Your current skin") : qsTr("%1's current skin").arg(place.who)) : place.look.title
                    role: "heading"
                    color: Theme.onArt
                }
                Label {
                    width: parent.width
                    visible: text.length > 0
                    text: place.cape.length > 0 ? [Capes.about(place.cape), place.capeMine ? qsTr("You have this cape too.") : "",
                                                   place.capeSeen > 0 ? qsTr("Portal has seen this cape on %Ln players.", "", place.capeSeen) : ""].filter(s => s.length > 0).join(" ")
                        : place.done ? qsTr("You're wearing this skin. Rejoin your world to see it in the game.")
                        : place.look && place.look.hidden ? qsTr("Only you can see this skin here.") : ""
                    color: Theme.onArtMuted
                    wrapMode: Text.WordWrap
                    maximumLineCount: 4
                    lineHeight: 1.2
                }
            }
            Flow {
                id: ways
                // One you wear now is in the game for everybody to see; one Portal's staff has to look at is not yours to show.
                readonly property bool mayHide: place.mineToChange && People.available && place.look !== null && place.look.hash.length > 0
                                                && (place.look.off ? true : !place.look.now && !place.look.hidden)
                width: parent.width
                spacing: 8
                visible: place.cape.length === 0 && place.look !== null

                Button {
                    objectName: "wardrobeWear"
                    visible: !place.done && !(place.own && place.look && place.look.now)
                    enabled: place.canWear
                    variant: "primary"
                    iconName: "shirt"
                    busy: Wardrobe.applying && place.asking
                    text: qsTr("Wear it")
                    tip: Wardrobe.signedIn ? "" : qsTr("Sign in with your Minecraft account first.")
                    onClicked: wearAsk.open()
                }
                Button {
                    objectName: "wardrobeKeep"
                    visible: !place.done && place.look !== null && place.look.file.length > 0
                    onArt: true
                    iconName: "bookmark"
                    text: qsTr("Save")
                    tip: qsTr("Saves a copy to your wardrobe")
                    onClicked: place.keep()
                }
                Button {
                    objectName: "wardrobeHide"
                    visible: ways.mayHide
                    onArt: true
                    iconName: place.look && place.look.off ? "eye" : "eye-off"
                    text: place.look && place.look.off ? qsTr("Show") : qsTr("Hide")
                    tip: place.look && place.look.off ? qsTr("Everyone will see this skin on your profile") : qsTr("Nobody else will see this skin on your profile")
                    onClicked: People.change(place.look.off ? { showSkin: place.look.hash } : { hideSkin: place.look.hash })
                }
                Button {
                    id: lookMore
                    objectName: "wardrobeMore"
                    visible: place.look !== null && place.look.file.length > 0
                    onArt: true
                    iconName: "ellipsis"
                    tip: qsTr("More")
                    onClicked: lookMenu.popup(lookMore, 0, lookMore.height + 6)
                }
            }
        }
    }

    readonly property var capes: page.capes
    readonly property string capeName: {
        const one = capes.find(c => c.hash === cape)
        return one ? Capes.name(one.hash, one.name) : ""
    }
    // How many players the service has seen with it. An older service does not say.
    readonly property int capeSeen: (capes.find(c => c.hash === cape) || {}).players || 0
    readonly property bool capeMine: !own && ((People.mine.profile && People.mine.profile.capes) || []).some(c => c.hash === cape)

    // ---- What there is

    Column {
        id: lists
        x: place.wide ? stage.width + 36 : 0
        y: place.wide ? 0 : stage.height + 28
        width: parent.width - x
        spacing: 40

        ProfileSection {
            title: qsTr("Skins")
            // Yours are kept, worn and edited in the Wardrobe.
            action: place.mineToChange ? qsTr("Open the Wardrobe") : ""
            onActed: place.page.navigate("wardrobe", {})

            Flow {
                id: tiles
                readonly property int columns: Math.max(2, Math.floor((width + 10) / 138))
                width: parent.width
                spacing: 10

                Repeater {
                    model: place.looks

                    LookTile {
                        required property var modelData
                        required property int index
                        objectName: "look-" + index
                        width: Math.floor((tiles.width - (tiles.columns - 1) * 10) / tiles.columns)
                        look: modelData
                        on: place.cape.length === 0 && place.look !== null && place.look.key === modelData.key
                        onClicked: {
                            place.cape = ""
                            place.show(modelData.key)
                        }
                    }
                }
            }
            Label {
                topPadding: 12
                width: parent.width
                visible: text.length > 0
                text: place.mineToChange ? qsTr("Every new skin you wear is added here, and everyone can see it. To hide an older one, click it and choose Hide.")
                    : qsTr("Portal adds a skin when it sees %1 change it, so older ones can be missing.").arg(place.who)
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
            Item { width: 1; height: 12; visible: addOlder.visible }
            Button {
                id: addOlder
                objectName: "wardrobeAddOlder"
                visible: place.mineToChange && People.available && place.older.length > 0
                iconName: "plus"
                text: qsTr("Add older skins")
                onClicked: olderAsk.build().begin()
            }
        }

        ProfileSection {
            visible: place.capes.length > 0
            title: qsTr("Capes")

            Flow {
                id: capeTiles
                readonly property int columns: Math.max(1, Math.floor((width + 10) / 280))
                width: parent.width
                spacing: 10
                Repeater {
                    model: place.capes
                    ProfileCape {
                        required property var modelData
                        objectName: "wardrobeCape-" + modelData.hash
                        width: Math.floor((capeTiles.width - (capeTiles.columns - 1) * 10) / capeTiles.columns)
                        large: true
                        hash: modelData.hash
                        said: modelData.name || ""
                        on: place.cape === modelData.hash
                        onPicked: {
                            place.cape = on ? "" : modelData.hash
                            place.changed()
                        }
                    }
                }
            }
            Label {
                topPadding: 12
                width: parent.width
                visible: place.mineToChange
                text: qsTr("Everyone can see your capes. Portal adds a cape when it sees you wear it.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
        }

        ProfileNames {
            id: names
            objectName: "wardrobeNames"
            visible: count > 1
            width: parent.width
            own: place.own
            player: place.player
            said: place.page.names
            current: place.who
            since: place.page.facts.nameSince || 0
            told: place.page.heard
            changing: place.mineToChange
        }
    }

    // Your older skins this PC remembers, that Mojang still has under a name, and that are not on the page yet.
    readonly property var older: {
        const history = mineToChange ? Wardrobe.history : null
        if (!history || history.count < 1)
            return []
        const have = {}
        for (const one of looks)
            if (one.hash)
                have[one.hash] = true
        const out = []
        for (let i = 0; i < history.count; i++) {
            const one = history.entry(history.keyAt(i))
            if (one && one.texture && !have[one.texture] && !one.wearing)
                out.push(one)
        }
        return out
    }

    LazyMenu {
        id: lookMenu
        menu: Menu {
            MenuItem {
                objectName: "lookSave"
                text: qsTr("Save as a picture...")
                iconName: "download"
                onTriggered: Wardrobe.saveLook(place.look.file, place.who)
            }
            MenuItem {
                objectName: "lookRemove"
                visible: place.mineToChange && place.look !== null && place.look.hash.length > 0 && place.look.own
                height: visible ? implicitHeight : 0
                text: qsTr("Delete from my profile")
                iconName: "x"
                onTriggered: {
                    const hash = place.look.hash
                    place.picked = ""
                    People.removeSkin(hash)
                }
            }
            MenuItem {
                objectName: "lookReport"
                visible: !place.own && !place.page.staff && place.look !== null && place.look.hash.length > 0
                height: visible ? implicitHeight : 0
                text: qsTr("Report this skin...")
                iconName: "flag"
                onTriggered: reportAsk.build().ask()
            }
        }
    }
    LazyDialog {
        id: wearAsk
        dialog: Dialog {
            id: wearDialog
            objectName: "wearDialog"
            title: place.own ? qsTr("Wear this skin again?") : qsTr("Wear this skin of %1's?").arg(place.who)
            subtitle: qsTr("This changes the skin on your Minecraft account. The skin you wear now stays in your wardrobe.")
            actions: [
                Button { text: qsTr("Cancel"); onClicked: wearDialog.close() },
                Button {
                    objectName: "wearConfirm"
                    variant: "primary"
                    iconName: "shirt"
                    text: qsTr("Wear it")
                    onClicked: {
                        wearDialog.close()
                        place.wear()
                    }
                }
            ]
        }
    }
    LazyDialog {
        id: reportAsk
        dialog: ReportDialog {
            title: qsTr("Report this skin?")
            subtitle: qsTr("Portal staff will check it. The player isn't told who reported them.")
            whys: [ "rude", "sexual", "other" ]
            onReported: why => People.reportSkin(place.page.personId, place.look.hash, why)
        }
    }
    LazyDialog {
        id: olderAsk
        dialog: OlderSkinsDialog { skins: place.older }
    }
}
