import QtQuick
import Portal
import Portal.Backend
import Portal.Skin
import "../home"

// Everything somebody has worn: a stage with them on it at the left, their skins, capes and names at the right. A skin
// can be tried on beside them before it is worn, worn, kept, or saved as a picture. A cape is only ever looked at:
// Minecraft lets nobody wear one they do not own, and it says so.
Item {
    id: place

    required property var page
    required property var player
    property var looks: []
    property string picked: ""         // the key of the skin on the stage, or "" for what they wear now
    property string cape: ""           // the hash of a cape hung on them to look at
    property bool trying: false        // you stand beside them in it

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
            App.toast("success", had ? qsTr("It is in your wardrobe already") : qsTr("Kept in your wardrobe"), qsTr("It is called %1 there.").arg(skin.name))
    }
    Connections {
        target: Wardrobe
        function onWearSucceeded() { place.asking = false }
        function onWearFailed(skin, reason) {
            if (!place.asking)
                return
            place.asking = false
            App.toast("error", qsTr("That skin was not put on"), reason)
        }
    }

    implicitHeight: wide ? Math.max(stage.height, lists.height) : stage.height + 28 + lists.height

    // ---- The stage

    Item {
        id: stage
        // Beside a long list it stays in view, so a cape picked at the bottom is seen on them.
        y: place.wide ? Math.max(0, Math.min(place.scrolled + Math.min(84, place.roomHigh - height - 24), lists.height - height)) : 0
        width: place.wide ? Math.round(Math.min(440, place.width * 0.38)) : place.width
        // In a small window all of it fits under the head and the tabs, buttons included.
        height: place.wide ? 600 : Math.max(280, Math.min(460, place.roomHigh - 272))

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
        // They, in the middle until you stand beside them.
        Stander {
            id: they
            objectName: "wardrobeFigure"
            readonly property real room: stage.width
            width: place.trying ? Math.round(room * 0.58) : room
            height: stage.height - foot.height - 8
            source: place.trying && place.worn ? place.worn.file : place.look ? place.look.file : ""
            slim: place.trying && place.worn ? place.worn.slim : place.look !== null && place.look.slim
            capeSource: People.revision < 0 ? "" : place.cape.length > 0 ? People.cape(place.cape) : place.look && (place.look.now || place.trying) && place.player.cape.file ? place.player.cape.file : place.look && place.look.cape ? place.look.cape : ""
            Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.slow; easing.type: Easing.OutCubic } }
        }
        Connections {
            target: place
            // A cape hangs on the back.
            function onCapeChanged() { place.cape.length > 0 ? they.turnTo(156, 10) : they.resetView() }
        }
        Loader {
            id: you
            active: place.trying && place.look !== null
            x: Math.round(stage.width * 0.42)
            width: Math.round(stage.width * 0.58)
            height: they.height
            sourceComponent: Stander {
                objectName: "wardrobeYou"
                source: place.look.file
                slim: place.look.slim
                capeSource: {
                    const mine = Wardrobe.capes.find(c => c.capeId === Wardrobe.current.capeId)
                    return mine && mine.file ? mine.file : ""
                }
                yaw: -22
                homeYaw: -22
            }
        }
        // Who is who, only while there are two.
        Repeater {
            model: place.trying ? [place.who, qsTr("You, wearing it")] : []
            Label {
                required property string modelData
                required property int index
                x: index * stage.width / 2 + 12
                width: stage.width / 2 - 24
                y: 16
                horizontalAlignment: Text.AlignHCenter
                text: modelData
                role: "strong"
                color: Theme.onArt
            }
        }
        // Dark under the words, whatever the clothes.
        Rectangle {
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
            width: parent.width - 40
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 20
            spacing: 12

            Column {
                width: parent.width
                spacing: 2
                Label {
                    objectName: "wardrobeTitle"
                    width: parent.width
                    text: place.cape.length > 0 ? place.capeName : !place.look ? "" : place.look.now ? (place.own ? qsTr("What you wear now") : qsTr("What %1 wears now").arg(place.who)) : place.look.title
                    role: "heading"
                    color: Theme.onArt
                }
                Label {
                    width: parent.width
                    visible: text.length > 0
                    text: place.done ? qsTr("You wear it now. Minecraft shows it the next time you join a world.")
                        : place.cape.length > 0 ? (place.capeMine ? qsTr("You have this one too. Put it on in your wardrobe.") : place.own ? "" : qsTr("Only to look at: a cape can't be copied to your account."))
                        : place.look && place.look.hidden ? qsTr("Only you see this one here.")
                        : place.look && place.look.seen && !place.own ? qsTr("Seen on this PC.") : ""
                    color: Theme.onArtMuted
                    wrapMode: Text.WordWrap
                    maximumLineCount: 3
                    lineHeight: 1.2
                }
            }
            Flow {
                width: parent.width
                spacing: 8
                visible: place.cape.length > 0 || place.look !== null

                Button {
                    objectName: "wardrobeWear"
                    visible: place.cape.length === 0 && !place.done && !(place.own && place.look && place.look.now)
                    enabled: place.canWear
                    variant: "primary"
                    iconName: "shirt"
                    busy: Wardrobe.applying && place.asking
                    text: qsTr("Wear it")
                    tip: Wardrobe.signedIn ? "" : qsTr("Sign in with your Minecraft account first.")
                    onClicked: wearAsk.open()
                }
                Button {
                    objectName: "wardrobeBack"
                    visible: place.done && place.cape.length === 0 && Wardrobe.wayBack.length > 0
                    onArt: true
                    iconName: "rotate-ccw"
                    text: qsTr("Put mine back on")
                    onClicked: Wardrobe.wearFromHistory(Wardrobe.wayBack)
                }
                Button {
                    objectName: "wardrobeKeep"
                    visible: place.cape.length === 0 && !place.done && place.look !== null && place.look.file.length > 0
                    onArt: true
                    iconName: "bookmark"
                    text: qsTr("Keep it")
                    tip: qsTr("Puts a copy in your wardrobe")
                    onClicked: place.keep()
                }
                Button {
                    objectName: "wardrobeCapeOff"
                    visible: place.cape.length > 0
                    onArt: true
                    iconName: "rotate-ccw"
                    text: qsTr("Take the cape off")
                    onClicked: place.cape = ""
                }
                // Beside them, you in it: before anything goes on your account.
                Button {
                    objectName: "wardrobeTry"
                    visible: place.cape.length === 0 && !place.own && place.look !== null && place.look.file.length > 0
                    onArt: true
                    iconName: place.trying ? "x" : "users"
                    text: place.trying ? qsTr("Only %1").arg(place.who) : qsTr("Try it on")
                    Accessible.checkable: true
                    Accessible.checked: place.trying
                    onClicked: place.trying = !place.trying
                }
                Button {
                    id: lookMore
                    objectName: "wardrobeMore"
                    visible: place.cape.length === 0 && place.look !== null && place.look.file.length > 0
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
        return one ? one.name || qsTr("A cape") : ""
    }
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
                text: place.mineToChange ? (place.page.who.skins === "nobody" || !place.page.who.skins ? qsTr("Portal does not note your skins now. You can turn that on in Settings, under Your profile.")
                                                                                                  : qsTr("Each new skin you put on joins this list. You can take any of them off."))
                    : qsTr("The skins %1 was seen in since Portal began to note them, not every one they ever had.").arg(place.who)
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
                visible: place.mineToChange && People.available && place.older.length > 0 && !!place.page.who.skins && place.page.who.skins !== "nobody"
                iconName: "plus"
                text: qsTr("Add my older skins")
                onClicked: olderAsk.build().begin()
            }
        }

        ProfileSection {
            visible: place.capes.length > 0
            title: place.own ? qsTr("Your capes") : qsTr("Capes seen on them")

            Flow {
                width: parent.width
                spacing: 10
                Repeater {
                    model: place.capes
                    ProfileCape {
                        required property var modelData
                        objectName: "wardrobeCape-" + modelData.hash
                        width: 124
                        height: 172
                        large: true
                        hash: modelData.hash
                        name: modelData.name || qsTr("A cape")
                        on: place.cape === modelData.hash
                        onPicked: {
                            place.trying = false
                            place.cape = on ? "" : modelData.hash
                            place.changed()
                        }
                    }
                }
            }
        }

        ProfileNames {
            visible: count > 1
            width: parent.width
            own: place.own
            player: place.player
            said: place.page.names
            current: place.who
            byMonth: place.page.stranger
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
                visible: place.mineToChange && place.look !== null && place.look.hash.length > 0 && !place.look.now
                height: visible ? implicitHeight : 0
                text: qsTr("Take it off my profile")
                iconName: "x"
                onTriggered: {
                    const hash = place.look.hash
                    place.picked = ""
                    People.removeSkin(hash)
                }
            }
            MenuItem {
                objectName: "lookReport"
                visible: !place.own && place.look !== null && place.look.hash.length > 0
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
            subtitle: qsTr("It goes on your Minecraft account, so everybody sees you in it. A copy stays in your wardrobe, and the skin you wear now can be put back on.")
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
            subtitle: qsTr("Somebody at Portal looks at it. The player is not told who reported them.")
            whys: [ "rude", "sexual", "other" ]
            onReported: why => People.reportSkin(place.page.personId, place.look.hash, why)
        }
    }
    LazyDialog {
        id: olderAsk
        dialog: OlderSkinsDialog { skins: place.older }
    }
}
