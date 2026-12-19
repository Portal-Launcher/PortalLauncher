import QtQuick
import Portal
import Portal.Backend

// The lists one project is in, ticked, with a way to make another. With no lists
// yet, the two most people make first are offered as they are.
Menu {
    id: menu

    // A project key or a Discover hit.
    property var what: null
    // A file in a Content tab, starred first when it is put in a list.
    property var seed: null
    property int dynamic: 0
    // Whether it ends with Favorites itself; not when it is a menu inside one that already offers it.
    property bool offersStar: true

    readonly property string key: Favorites.revision >= 0 && what !== null ? Favorites.keyOf(what) : ""

    width: 260

    function star() {
        if (seed && !Favorites.hasContent(seed))
            Favorites.toggleContent(seed)
    }

    function fill() {
        while (dynamic > 0) {
            takeItem(0).destroy()
            dynamic--
        }
        const lists = Favorites.lists
        const mine = key !== "" ? Favorites.listsOf(key) : []
        const rows = lists.length > 0 ? lists.map(l => ({ text: l.name, checkable: true, checked: mine.indexOf(l.id) >= 0, run: () => {
            menu.star()
            Favorites.setInList(menu.what, l.id, mine.indexOf(l.id) < 0)
        } })) : [qsTr("Every instance"), qsTr("To try")].map(name => ({ text: name, iconName: "list-plus", run: () => {
            menu.star()
            Favorites.addList(name, menu.what)
        } }))
        for (let i = 0; i < rows.length; i++)
            insertItem(i, entry.createObject(null, rows[i]))
        dynamic = rows.length
    }

    onAboutToShow: fill()

    Component {
        id: entry

        MenuItem {
            property var run: null
            onTriggered: if (run) run()
        }
    }

    MenuItem {
        text: qsTr("New list")
        iconName: "plus"
        onTriggered: naming.ask("", "")
    }
    MenuSeparator {
        visible: menu.offersStar
        height: visible ? implicitHeight : 0
    }
    MenuItem {
        visible: menu.offersStar
        text: menu.key !== "" ? qsTr("Remove from Favorites") : qsTr("Add to Favorites")
        iconName: menu.key !== "" ? "star-off" : "star"
        onTriggered: {
            if (menu.seed)
                Favorites.toggleContent(menu.seed)
            else
                Favorites.toggle(menu.what)
        }
    }

    FavoriteNameDialog {
        id: naming
        onNamed: (listId, name) => {
            menu.star()
            Favorites.addList(name, menu.what)
        }
    }
}
