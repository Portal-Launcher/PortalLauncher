import QtQuick
import Portal
import Portal.Backend
import Portal.Skin

// One of the two who are compared: from the knees up at their side of the picture, turned to the other.
Item {
    id: figure

    property string uuid
    property string name
    property bool first: true          // the one on the left
    property bool running: true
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

    SkinView {
        anchors.fill: parent
        source: figure.skin.file ?? ""
        slim: figure.skin.slim === true
        pose: figure.act.length > 0 && !figure.wings ? figure.act : "idle"
        showElytra: figure.wings
        elytraSpread: figure.wings
        // Half open, both wings are in the picture and look like wings.
        wingReach: 0.16
        wingColor: Theme.mix(Theme.accent, Theme.inkPale, 0.8)
        turntable: false
        interactive: false
        lookEnabled: false
        paused: Theme.reduceMotion || !figure.running || !Window.active
        restAfter: 4000
        floor: false
        insetTop: 6
        insetBottom: -Math.round(height * 0.42)
        insetLeft: -80
        insetRight: -80
        // They keep their size and their place, whatever they do.
        steady: true
        // The light is between them.
        keyRight: figure.first
        // With wings they turn further to each other, or the near one would reach over the numbers.
        property real turn: figure.wings ? 44 : 28
        Behavior on turn { enabled: !Theme.reduceMotion; NumberAnimation { duration: 420; easing.type: Easing.OutCubic } }
        yaw: figure.first ? turn : -turn
        homeYaw: yaw
        pitch: 5
        homePitch: 5
        rimColor: figure.keyLight
        glowColor: Theme.mix(Theme.onArt, figure.keyLight, 0.4)
        placeholderColor: Theme.mix(Theme.mix(Theme.inkPale, Theme.obsidian, 0.6), figure.keyLight, 0.3)
        fadeDuration: Theme.reduceMotion ? 0 : 440
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("%1 in their skin").arg(figure.name)
    }
}
