import QtQuick
import Portal
import Portal.Backend
import Portal.Skin

// One of the two on the stage: turned to the other, in the light of their own skin, on a floor the two share. Both
// figures have the whole stage and stand to one side of it, so neither light has an edge where the other begins.
Item {
    id: figure

    property string uuid
    property string name
    property bool first: true          // the one on the left
    // How much of the stage's width they stand in.
    property real stand: width * 0.36
    property bool running: true
    property bool wings: false         // what the two flew together is being looked at

    readonly property var skin: {
        if (uuid.length === 0 || Busts.revision < 0)
            return ({})
        const own = Busts.account(uuid)
        return own.file ? own : Busts.player(uuid)
    }
    readonly property var light: skin.file && People.light ? People.light(skin.file) : ({})
    readonly property color keyLight: light.key ? light.key : Theme.accent
    readonly property color fillLight: light.fill ? light.fill : keyLight
    readonly property color tone: Theme.dark ? Theme.mix(keyLight, Theme.onArt, 0.12) : Theme.mix(keyLight, Theme.text, 0.42)

    ProfileGlow {
        anchors.fill: parent
        keyLight: figure.keyLight
        fillLight: figure.fillLight
        stands: figure.first ? figure.stand / 2 : figure.width - figure.stand / 2
        pair: true
    }
    SkinView {
        anchors.fill: parent
        source: figure.skin.file ?? ""
        slim: figure.skin.slim === true
        pose: "idle"
        showElytra: figure.wings
        elytraSpread: figure.wings
        wingColor: Theme.mix(Theme.accent, Theme.inkPale, 0.62)
        turntable: false
        interactive: false
        lookEnabled: false
        paused: Theme.reduceMotion || !figure.running || !Window.active
        restAfter: 2500
        floor: true
        insetTop: 6
        insetBottom: 0
        // Open wings go out on the far side, and stay off the sums between the two.
        property real spill: figure.wings ? 160 : 0
        Behavior on spill { enabled: !Theme.reduceMotion; NumberAnimation { duration: 360; easing.type: Easing.OutCubic } }
        insetLeft: figure.first ? -spill : figure.width - figure.stand - spill / 8
        insetRight: figure.first ? figure.width - figure.stand - spill / 8 : -spill
        // The light is between them.
        keyRight: figure.first
        yaw: figure.first ? 30 : -30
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
}
