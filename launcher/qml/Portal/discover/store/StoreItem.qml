import QtQuick
import Portal
import Portal.Backend
import ".."

// What everything you can open on the front page has in common, whatever it looks like: a
// project, what it can do right now, and the keyboard, menu and screen reader that go with it.
Item {
    id: item

    // One thing the front page shows: { hit, why, line, gain }.
    property var entry: null
    readonly property var hit: entry ? entry.hit : null
    readonly property string why: reasonOf(entry)
    // Where the button and its menu are; whoever draws the item says.
    property Item actionItem: null

    // Away from the section it was in, what goes with an instance says which one.
    function reasonOf(one) {
        const about = one && one.instanceId ? Library.byId(one.instanceId) : null
        if (about)
            return (one.hit.type === "mod" ? qsTr("Goes with %1") : qsTr("Because you play %1")).arg(about.name)
        return one && one.why ? one.why : ""
    }

    signal opened()
    signal installRequested(Item anchor)
    signal instanceRequested(string instanceId)

    readonly property bool hovered: hover.hovered
    readonly property bool hot: hover.hovered || activeFocus
    readonly property alias state_: card
    // Pressed, away from its button.
    readonly property bool down: area.pressed && (area.pressedButtons & Qt.LeftButton) !== 0
    // The front page walks between everything that says this with the arrow keys and a controller's pad.
    readonly property bool storeStop: true

    // What flies into the project's page when this is opened.
    property Item flightIcon: null
    property Item flightTitle: null

    activeFocusOnTab: true

    Accessible.role: Accessible.Button
    Accessible.name: hit ? hit.title : ""
    Accessible.description: [why, card.statusText, hit ? hit.summary : ""].filter(t => t !== "").join(". ")
    Accessible.onPressAction: item.opened()

    Keys.onReturnPressed: event => event.modifiers & Qt.ControlModifier ? item.act() : item.opened()
    Keys.onEnterPressed: event => event.modifiers & Qt.ControlModifier ? item.act() : item.opened()
    Keys.onSpacePressed: item.opened()
    Keys.onPressed: event => {
        if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier)) {
            Favorites.toggle(item.hit)
            event.accepted = true
        } else if (event.key === Qt.Key_Menu) {
            item.offer()
            event.accepted = true
        }
    }

    function act() {
        if (card.kind === "installed")
            item.instanceRequested(card.info.instanceId)
        else if (card.kind === "failed")
            Discover.retry(card.job)
        else if (card.primary)
            item.installRequested(actionItem || item)
    }

    property var offerMenu: null
    function offer() {
        if (!offerMenu) {
            const component = Qt.createComponent("../DiscoverResultMenu.qml")
            if (component.status !== Component.Ready) {
                console.warn(component.errorString())
                return
            }
            offerMenu = component.createObject(item, { act: () => item.act(), openInstance: id => item.instanceRequested(id) })
        }
        offerMenu.hit = item.hit
        const anchor = actionItem && actionItem.visible ? actionItem : item
        offerMenu.popup(anchor, 0, anchor.height + 6)
    }

    DiscoverCardState {
        id: card
        hit: item.hit
    }
    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }
    MouseArea {
        id: area
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: ahead.press()
        onClicked: mouse => mouse.button === Qt.RightButton ? item.offer() : item.opened()
    }
    DiscoverAhead {
        id: ahead
        hit: item.hit
        hovered: hover.hovered
    }
}
