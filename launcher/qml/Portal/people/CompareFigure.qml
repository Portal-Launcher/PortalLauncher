import QtQuick
import Portal
import Portal.Backend
import Portal.Skin

// One of the two who are compared: at their side of the page, turned to the other, in the light of their own skin.
Item {
    id: figure

    property string uuid
    property string name
    property bool first: true          // the one on the left
    // How much of the stage's width they stand in.
    property real stand: width * 0.36
    property bool running: true
    property real headroom: 6               // how far down their head is
    property real strength: 1          // of their light: whoever leads has more of it
    property string act: ""            // what they do for the number that is looked at: a pose, or "wings"
    readonly property bool wings: act === "wings"

    readonly property var skin: {
        if (uuid.length === 0 || Busts.revision < 0)
            return ({})
        const own = Busts.account(uuid)
        return own.file ? own : Busts.player(uuid)
    }
    readonly property var light: skin.file && People.light ? People.light(skin.file) : ({})
    readonly property color keyLight: light.key ? light.key : Theme.accent
    readonly property color fillLight: light.fill ? light.fill : keyLight
    // As ink. Two skins of nearly one colour would read as one player, so the second keeps clear of the first.
    property color apartFrom: "transparent"
    readonly property color ownTone: Theme.dark ? Theme.mix(keyLight, Theme.onArt, 0.12) : Theme.mix(keyLight, Theme.text, 0.62)
    readonly property color tone: {
        const near = 60 / 360
        const away = apartFrom.a > 0 && apartFrom.hslSaturation > 0.12 && ownTone.hslSaturation > 0.12 ? ((ownTone.hslHue - apartFrom.hslHue + 1.5) % 1) - 0.5 : 1
        if (Math.abs(away) >= near)
            return ownTone
        return Qt.hsla((apartFrom.hslHue + (away < 0 ? -near : near) + 1) % 1, ownTone.hslSaturation, ownTone.hslLightness, 1)
    }

    ProfileGlow {
        anchors.fill: parent
        keyLight: figure.keyLight
        fillLight: figure.fillLight
        stands: figure.stand / 2
        // The one on the right is the same light the other way round.
        transform: Scale { origin.x: figure.width / 2; xScale: figure.first ? 1 : -1 }
        opacity: figure.strength
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: 320; easing.type: Easing.OutCubic } }
    }
    SkinView {
        anchors.fill: parent
        source: figure.skin.file ?? ""
        slim: figure.skin.slim === true
        pose: figure.act.length > 0 && !figure.wings ? figure.act : "idle"
        showElytra: figure.wings
        elytraSpread: figure.wings
        // Half open, both wings are on the stage and look like wings.
        wingReach: 0.27
        wingColor: Theme.mix(Theme.accent, Theme.inkPale, 0.8)
        turntable: false
        interactive: false
        lookEnabled: false
        paused: Theme.reduceMotion || !figure.running || !Window.active
        restAfter: 4000
        floor: true
        insetTop: figure.headroom
        insetBottom: 8
        // They keep their size and their place, whatever they do. Around somebody who stands there is air: it is let go of.
        steady: true
        readonly property real spill: figure.stand * 0.16
        // Who sits has a hand out to the side, and it stays off the numbers.
        property real aside: figure.act === "sit" ? figure.stand * 0.06 : 0
        Behavior on aside { enabled: !Theme.reduceMotion; NumberAnimation { duration: 420; easing.type: Easing.OutCubic } }
        insetLeft: (figure.first ? -aside : figure.width - figure.stand + aside) - spill
        insetRight: (figure.first ? figure.width - figure.stand + aside : -aside) - spill
        // The light is between them.
        keyRight: figure.first
        // With wings they turn further to each other, or the near one would reach over the numbers.
        property real turn: figure.wings ? 44 : 30
        Behavior on turn { enabled: !Theme.reduceMotion; NumberAnimation { duration: 420; easing.type: Easing.OutCubic } }
        yaw: figure.first ? turn : -turn
        homeYaw: yaw
        pitch: 6
        homePitch: 6
        floorColor: Theme.dark ? Theme.mix(Theme.surface, figure.fillLight, 0.10) : Theme.mix(Theme.mix(Theme.surface, figure.fillLight, 0.10), Theme.text, 0.05)
        shadowColor: Theme.alpha(Theme.dark ? Theme.obsidian : Theme.mix(Theme.obsidian, figure.fillLight, 0.3), Theme.dark ? 0.72 : 0.3)
        rimColor: Theme.dark ? figure.keyLight : Theme.surface
        glowColor: Theme.mix(Theme.onArt, figure.keyLight, 0.4)
        placeholderColor: Theme.mix(Theme.mix(Theme.dark ? Theme.raised : Theme.pressed, Theme.textDim, 0.25), figure.keyLight, 0.32)
        fadeDuration: Theme.reduceMotion ? 0 : 440
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("%1 in their skin").arg(figure.name)
    }
    // A wing that reaches past the page goes into the dark instead of being cut off.
    Rectangle {
        x: figure.first ? -1 : figure.width - width + 1
        width: Math.round(figure.stand * 0.12) + 1
        height: figure.height
        topLeftRadius: figure.first ? 14 : 0
        opacity: figure.wings ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: 420 } }
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: figure.first ? 0 : 1; color: Theme.window }
            GradientStop { position: figure.first ? 1 : 0; color: Theme.alpha(Theme.window, 0) }
        }
    }
}
