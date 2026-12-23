import QtQuick
import Portal

// Related settings on one flat ground, with an optional name above them. Hides itself
// when a search leaves none of its rows standing, or when all of its rows are
// advanced ones and Advanced settings is off.
Column {
    id: group

    property string title: ""
    property string caption: ""
    default property alias rows: inner.data

    readonly property bool isSettingsGroup: true
    readonly property int shownCount: {
        let n = 0
        for (const child of inner.children) {
            if (child.isSettingRow && child.shown)
                n++
        }
        return n
    }
    readonly property int changedCount: {
        let n = 0
        for (const child of inner.children) {
            if (child.isSettingRow && child.changed)
                n++
        }
        return n
    }

    // Stays until the last row has finished leaving, so a group of advanced rows closes with them.
    readonly property bool live: {
        for (const child of inner.children) {
            if (child.isSettingRow && child.reveal > 0)
                return true
        }
        return false
    }

    // How well the best row here answers the search, for putting groups in order.
    readonly property real best: {
        let top = 0
        for (const child of inner.children) {
            if (child.isSettingRow && child.shown)
                top = Math.max(top, child.score)
        }
        return top
    }

    // Puts the rows in order of how well they answer the search, or back where they were
    // written. The order they had is taken the first time, and again once a search is over,
    // so rows a list adds meanwhile keep their place.
    property var natural: null
    function arrange(ranked) {
        const kids = []
        for (const child of inner.children)
            kids.push(child)
        if (natural === null)
            natural = kids
        const known = natural.filter(k => kids.indexOf(k) >= 0).concat(kids.filter(k => natural.indexOf(k) < 0))
        const wanted = ranked ? SettingsUi.ranked(known, k => k.isSettingRow && k.shown ? k.score : -1) : known
        SettingsUi.restack(kids, wanted)
        if (!ranked)
            natural = null
    }

    width: parent ? parent.width : 0
    spacing: 14
    visible: live
    opacity: shownCount > 0 ? 1 : 0

    Behavior on opacity {
        enabled: SettingsUi.revealing
        NumberAnimation { duration: Theme.normal }
    }

    SettingsGroupHead {
        title: group.title
        caption: group.caption
    }

    // A flat step up from the page, no border: depth comes from the tone.
    Rectangle {
        width: parent.width
        height: inner.height
        radius: Theme.radiusLg
        color: Theme.surface

        Column {
            id: inner
            width: parent.width

            // By where it stands and not by its place among the children: rows a list adds later come last there, and
            // being moved up tells nobody.
            readonly property Item firstShown: {
                let first = null
                for (const child of children) {
                    if (child.isSettingRow && child.shown && (first === null || child.y < first.y))
                        first = child
                }
                return first
            }
        }
    }
}