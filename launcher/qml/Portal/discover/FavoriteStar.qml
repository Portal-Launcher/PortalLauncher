import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend

// Adds a project to Favorites, or takes it out, in one click. A right click (or
// the Menu key) on it puts it in a list. Every star reads the same record, so a
// project starred anywhere is starred everywhere in the same frame.
T.AbstractButton {
    id: star

    // What it is for: a Discover hit, a project key, or a file in an instance's Content tab.
    property var hit: null
    property string key: ""
    property var fileItem: null
    // The project's name, for the screen reader and the tip.
    property string name: hit ? hit.title : fileItem ? fileItem.name : ""
    property real glyphSize: 16
    // Out of the way until wanted: the outline shows only while `reveal` is true, a filled star always.
    property bool reveal: true
    // On a picture, in the picture's ink.
    property bool onArt: false
    // With its word beside it, the way the project page shows it.
    property bool labelled: false

    readonly property bool on: Favorites.revision >= 0 && (fileItem ? Favorites.hasContent(fileItem) : hit ? Favorites.has(hit) : key !== "" && Favorites.has(key))
    readonly property color ink: onArt ? Theme.onArt : on ? Theme.accentText : hovered || visualFocus ? Theme.text : Theme.textDim

    implicitWidth: labelled ? row.implicitWidth + 26 : glyphSize + 12
    implicitHeight: labelled ? Theme.controlHeight : glyphSize + 12
    opacity: on || reveal || hovered || visualFocus ? 1 : 0
    enabled: hit !== null || key !== "" || (fileItem !== null && Favorites.contentKey(fileItem) !== "")
    hoverEnabled: true
    focusPolicy: labelled ? Qt.StrongFocus : Qt.TabFocus

    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.checked: on
    Accessible.name: qsTr("Favorite, %1").arg(name)
    Accessible.description: qsTr("Right-click or the Menu key for lists")
    Accessible.onPressAction: toggle()
    Accessible.onToggleAction: toggle()

    Behavior on opacity {
        NumberAnimation { duration: Theme.fast }
    }

    function target() {
        return hit !== null ? hit : key
    }

    function toggle() {
        const was = on
        if (fileItem)
            Favorites.toggleContent(fileItem)
        else
            Favorites.toggle(target())
        if (was)
            return
        if (!Theme.reduceMotion)
            pop.restart()
        // The first star ever says where they go; after that the star speaks for itself.
        if (Library.pref("favorites.hinted", false) !== true) {
            Library.setPref("favorites.hinted", true)
            App.toastAction("info", qsTr("Added to Favorites"), qsTr("They are under Favorites in Discover. Right-click a star to put it in a list."), qsTr("Open Favorites"), "favorites.open")
        }
    }

    property var listsMenu: null
    function openLists() {
        if (!listsMenu) {
            const component = Qt.createComponent("FavoriteListsMenu.qml")
            if (component.status !== Component.Ready) {
                console.warn(component.errorString())
                return
            }
            listsMenu = component.createObject(star)
        }
        listsMenu.what = fileItem ? Favorites.contentKey(fileItem) : target()
        listsMenu.seed = fileItem
        listsMenu.popup(star, 0, star.height + 4)
    }

    onClicked: toggle()

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
            openLists()
            event.accepted = true
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            toggle()
            event.accepted = true
        }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: star.openLists()
    }

    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8

            FavoriteGlyph {
                id: glyph
                anchors.verticalCenter: parent.verticalCenter
                size: star.glyphSize
                filled: star.on
                color: star.ink
                fillColor: star.onArt ? Theme.onArt : Theme.accent

                SequentialAnimation on scale {
                    id: pop
                    running: false
                    NumberAnimation { to: 1.28; duration: Theme.fast; easing.type: Easing.OutCubic }
                    NumberAnimation { to: 1; duration: Theme.normal; easing.type: Easing.OutBack }
                }
            }
            Label {
                visible: star.labelled
                anchors.verticalCenter: parent.verticalCenter
                text: star.on ? qsTr("In Favorites") : qsTr("Add to Favorites")
                role: "strong"
                font.weight: Font.Medium
                color: star.onArt ? Theme.onArt : Theme.text
            }
        }
    }

    background: Rectangle {
        radius: star.labelled ? Theme.radius : 7
        color: star.labelled ? (star.onArt ? (star.down ? Theme.onArtWashDown : star.hovered ? Theme.onArtWashHover : Theme.onArtWash) : star.down ? Theme.pressed : star.hovered ? Theme.hover : Theme.raised)
                             : star.down ? Theme.pressed : star.hovered ? Theme.hover : "transparent"
        border.width: star.labelled && !star.onArt ? 1 : 0
        border.color: Theme.line

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: star.visualFocus
            ringRadius: parent.radius
        }
    }

    Tip {
        text: star.labelled ? qsTr("Right-click for lists") : star.on ? qsTr("Remove from Favorites") : qsTr("Add to Favorites")
        shown: star.hovered && !star.down
    }
}
