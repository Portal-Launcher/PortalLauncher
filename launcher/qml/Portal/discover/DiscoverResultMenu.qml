import QtQuick
import Portal
import Portal.Backend

// What a result offers besides opening it, for the Menu key and a controller's X: the
// card's own button, and Favorites. With the pointer these are on the card itself.
Menu {
    id: menu

    property var hit: null
    property string contextId: ""
    // What Favorites knows it by, when that is not the hit (a row in Favorites gives its key).
    property var what: hit
    // Does what the card's main button does: install, update, get the files, open the instance.
    property var act: null
    // Opens an installed modpack's instance, given its id.
    property var openInstance: null

    readonly property DiscoverCardState card: DiscoverCardState {
        hit: menu.hit
        contextId: menu.contextId
    }
    readonly property string kind: card.kind
    readonly property bool opensInstance: card.pack && kind === "installed"
    readonly property bool acts: kind === "install" || kind === "pick" || kind === "update" || kind === "failed" || kind === "blocked" || opensInstance
    readonly property bool busy: kind === "queued" || kind === "working"
    readonly property bool starred: Favorites.revision >= 0 && what !== null && Favorites.has(what)

    MenuItem {
        visible: menu.acts
        text: menu.opensInstance ? qsTr("Open instance") : menu.kind === "install" && menu.card.pack ? qsTr("Install") : menu.card.buttonText
        iconName: menu.opensInstance ? "play" : menu.kind === "update" ? "arrow-up" : menu.kind === "failed" ? "rotate-ccw" : menu.kind === "pick" ? "plus" : menu.kind === "blocked" ? "external-link" : "download"
        onTriggered: {
            if (menu.kind === "failed")
                Discover.retry(menu.card.job)
            else if (menu.opensInstance && menu.openInstance)
                menu.openInstance(menu.card.info.instanceId)
            else if (menu.act)
                menu.act()
        }
    }
    MenuItem {
        visible: menu.busy
        text: menu.kind === "queued" ? qsTr("Remove from queue") : qsTr("Cancel")
        iconName: "x"
        onTriggered: Discover.cancel(menu.card.job)
    }
    MenuSeparator {
        visible: menu.acts || menu.busy
        height: visible ? implicitHeight : 0
    }
    MenuItem {
        enabled: menu.what !== null
        text: menu.starred ? qsTr("Remove from Favorites") : qsTr("Add to Favorites")
        iconName: menu.starred ? "star-off" : "star"
        onTriggered: Favorites.toggle(menu.what)
    }
    FavoriteListsMenu {
        title: qsTr("Add to a list")
        what: menu.what
        offersStar: false
    }
}
