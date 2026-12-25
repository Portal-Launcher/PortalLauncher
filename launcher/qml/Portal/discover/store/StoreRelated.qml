import QtQuick
import Portal
import Portal.Backend

// What to look at after this project, under its description: packs that share the mods that make it what it is, or
// what the packs that have a mod carry as well. Nothing is asked before somebody has stayed for a moment.
Item {
    id: related

    required property Item host
    property var hit: null
    // The project is being read: only then is anything asked for.
    property bool wanted: false

    readonly property string about: hit ? hit.id : ""
    property var answer: ({ state: "", items: [] })
    readonly property bool there: answer.state === "ready"
    // Room for a heading and one row; no room at all when there is nothing to say.
    implicitHeight: there ? 62 + Math.round(rail.cardWidth * 9 / 16) + 68 : 0
    visible: there

    onAboutChanged: answer = { state: "", items: [] }
    function ask() {
        if (hit)
            answer = Storefront.related(hit)
    }
    Timer {
        interval: 700
        running: related.wanted && related.about !== "" && related.answer.state === ""
        onTriggered: related.ask()
    }
    Connections {
        target: Storefront
        function onRelatedChanged(id) {
            if (id === related.about)
                related.ask()
        }
    }

    // What a row of cards asks of the page it is on.
    QtObject {
        id: page
        signal opened(var hit, var origin)
        signal installRequested(var hit, Item anchor)
        signal instanceRequested(string instanceId)
        onOpened: (hit, origin) => related.host.showProject(hit)
        onInstallRequested: (hit, anchor) => related.host.install(hit, anchor)
        onInstanceRequested: id => related.host.openInstance(Library.byId(id))
    }

    StoreHeading {
        width: parent.width
        title: related.answer.title || ""
        reason: related.answer.reason || ""
        more: false
        paged: rail.contentWidth > rail.width + 1
        canBack: rail.contentX > 1
        canOn: rail.contentX < rail.contentWidth - rail.width - 1
        onTurned: by => rail.turn(by)
    }
    StoreRail {
        id: rail
        y: 62 - bleed
        width: parent.width + bleed * 2
        height: parent.height - y
        front: page
        items: related.answer.items
        spacing: 16
        across: Math.max(2, Math.min(5, Math.floor((parent.width + spacing) / (232 + spacing))))
        cardWidth: Math.floor((parent.width - (across - 1) * spacing) / across)
    }
}
