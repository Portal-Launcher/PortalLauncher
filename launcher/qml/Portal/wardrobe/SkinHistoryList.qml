import QtQuick
import Portal
import Portal.Backend

// The skins the account has worn, newest first, a row each. Only the rows on
// screen exist and each figure is a still drawn off the GUI thread, so a long
// history scrolls like a short one.
Item {
    id: panel

    property string selectedKey: ""
    property string menuKey: ""            // the row whose menu is open
    property bool keyNav: false
    readonly property var history: Wardrobe.history
    readonly property string phase: history ? history.state : "none"
    readonly property bool listed: phase === "ready" && history.count > 0
    readonly property string who: history && history.accountName.length > 0 ? history.accountName : qsTr("this account")
    readonly property alias list: list

    signal picked(string key)
    signal wearRequested(string key)
    signal editRequested(string key)
    signal keepRequested(string key)
    signal removeRequested(string key)
    signal menuRequested(string key, Item item, real x, real y)

    function reveal(key) {
        if (!history)
            return
        const row = history.indexOfKey(key)
        if (row < 0)
            return
        list.positionViewAtIndex(row, ListView.Contain)
    }

    // A record that could not be read was set aside; said once, above everything.
    Rectangle {
        id: damaged
        objectName: "historyDamaged"
        width: parent.width
        y: 8
        height: visible ? damagedWords.implicitHeight + 22 : 0
        visible: panel.history !== null && panel.history.setAside.length > 0 && panel.phase === "ready"
        radius: Theme.radiusLg
        color: Theme.alpha(Theme.warning, Theme.dark ? 0.1 : 0.08)
        border.width: 1
        border.color: Theme.alpha(Theme.warning, 0.4)

        Icon {
            x: 14
            y: 12
            name: "triangle-alert"
            size: 16
            color: Theme.warning
        }
        Label {
            id: damagedWords
            x: 40
            y: 11
            width: parent.width - 54
            text: qsTr("The history could not be read, so a new one was started. The old file is kept as %1.")
                  .arg(panel.history ? panel.history.setAside.split(/[\\/]/).pop() : "")
            role: "small"
            color: Theme.text
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
        }
    }

    ListView {
        id: list
        objectName: "historyList"
        x: -8
        y: damaged.visible ? damaged.y + damaged.height + 4 : 0
        width: parent.width + 16
        height: parent.height - y
        visible: panel.listed
        clip: true
        topMargin: 8
        bottomMargin: 24
        model: panel.history && panel.phase === "ready" ? panel.history : null
        reuseItems: false
        cacheBuffer: 360
        boundsBehavior: Flickable.StopAtBounds
        activeFocusOnTab: true
        currentIndex: -1
        highlightFollowsCurrentItem: false
        // The arrows walk the rows in Keys.onPressed below, and give up the ones a controller needs to leave.
        keyNavigationEnabled: false
        section.property: "group"
        section.criteria: ViewSection.FullString

        Accessible.role: Accessible.List
        Accessible.name: qsTr("Skins %1 has worn").arg(panel.who)

        SmoothWheel {
            flickable: list
        }
        ScrollBar.vertical: ScrollBar {}

        Keys.onPressed: event => {
            panel.keyNav = true
            const at = panel.history.indexOfKey(panel.selectedKey)
            const vertical = event.key === Qt.Key_Up || event.key === Qt.Key_Down
            // On a row's buttons Up and Down come back to the rows and the menu key is the row's too; the
            // rest of the keys are the button's.
            const focused = list.Window.activeFocusItem
            if (focused && focused !== list) {
                if (!vertical && event.key !== Qt.Key_Menu)
                    return
                list.forceActiveFocus()
            }
            // Past the first row Up is not taken, so it reaches the bar above, and past the last neither is Down.
            if (event.key === Qt.Key_Up && at === 0 || event.key === Qt.Key_Down && at >= 0 && at === panel.history.count - 1)
                return
            const step = d => {
                const next = at < 0 ? 0 : Math.max(0, Math.min(panel.history.count - 1, at + d))
                list.currentIndex = next
                if (list.currentItem)
                    panel.picked(list.currentItem.key)
                list.positionViewAtIndex(next, ListView.Contain)
            }
            if (event.key === Qt.Key_Down)
                step(1)
            else if (event.key === Qt.Key_Up)
                step(-1)
            else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && panel.selectedKey !== "")
                panel.wearRequested(panel.selectedKey)
            else if (event.key === Qt.Key_Delete && panel.selectedKey !== "")
                panel.removeRequested(panel.selectedKey)
            else if (event.key === Qt.Key_Menu && list.currentItem)
                panel.menuRequested(panel.selectedKey, list.currentItem, 40, 40)
            else
                return
            event.accepted = true
        }

        section.delegate: Item {
            required property string section

            width: list.width
            height: 34

            Label {
                x: 8
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 7
                width: parent.width - 16
                text: parent.section
                role: "strong"
                color: Theme.textMuted
            }
        }

        delegate: Item {
            id: row

            required property int index
            required property string key
            required property url file
            required property bool slim
            required property string capeId
            required property bool legacy
            required property string title
            required property string detail
            required property bool wearing
            required property var sources
            required property string shelfSkinId

            readonly property bool selected: panel.selectedKey === key
            readonly property var cape: capeId !== "" ? Wardrobe.capeById(capeId) : null
            readonly property bool lit: selected || hover.hovered || panel.menuKey === key

            objectName: "history-" + index
            width: list.width
            height: body.height + 4

            HoverHandler {
                id: hover
            }

            Rectangle {
                id: body
                x: 8
                width: parent.width - 16
                height: Math.max(108, words.implicitHeight + 24)
                radius: Theme.radiusLg
                color: row.selected ? Theme.accentWash : hover.hovered || panel.menuKey === row.key ? Theme.raised : "transparent"
                border.width: 1
                border.color: row.selected ? Theme.accentLine : hover.hovered ? Theme.line : "transparent"

                Accessible.role: Accessible.ListItem
                Accessible.name: row.title
                Accessible.description: row.detail

                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }

                TapHandler {
                    acceptedButtons: Qt.LeftButton
                    onTapped: {
                        list.forceActiveFocus()
                        panel.keyNav = false
                        list.currentIndex = row.index
                        panel.picked(row.key)
                    }
                    onDoubleTapped: panel.wearRequested(row.key)
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: eventPoint => panel.menuRequested(row.key, body, eventPoint.position.x, eventPoint.position.y)
                }

                // In a well of its own, as on the cards of the other shelves.
                Rectangle {
                    x: 8
                    y: 8
                    width: 64
                    height: 92
                    radius: Theme.radius
                    color: Theme.sunken
                }
                StillFigure {
                    id: figure
                    x: 10
                    y: 11
                    width: 60
                    height: 88
                    file: row.file
                    cape: row.cape ? row.cape.file : ""
                    slim: row.slim
                    shadow: false
                    turnedYaw: 204
                    turned: (hover.hovered || (list.activeFocus && panel.keyNav && row.selected)) && !Theme.reduceMotion
                }

                Column {
                    id: words
                    x: 86
                    y: 14
                    width: parent.width - x - 14
                    spacing: 3
                    // The lines stop short of the buttons.
                    readonly property real beside: width - actions.width - 6

                    Label {
                        width: words.beside
                        text: row.title
                        color: row.wearing ? Theme.positive : Theme.text
                        role: "strong"
                        elide: Text.ElideRight
                    }
                    Label {
                        width: words.beside
                        visible: text.length > 0
                        text: row.detail
                        role: "small"
                        color: Theme.textMuted
                        elide: Text.ElideRight
                    }
                    Label {
                        width: words.beside
                        visible: row.selected
                        text: {
                            const bits = row.sources.map(s => s.label).filter(l => l !== row.detail)
                            bits.push(row.slim ? qsTr("Slim arms") : qsTr("Classic arms"))
                            if (row.legacy)
                                bits.push(qsTr("Old layout"))
                            if (row.shelfSkinId !== "")
                                bits.push(qsTr("In your wardrobe"))
                            return bits.join(", ")
                        }
                        role: "meta"
                        color: Theme.textDim
                        elide: Text.ElideRight
                    }
                }

                Row {
                    id: actions
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    y: 10
                    spacing: 2
                    opacity: row.lit || (list.activeFocus && panel.keyNav && row.selected) ? 1 : 0
                    visible: opacity > 0

                    Behavior on opacity {
                        NumberAnimation { duration: Theme.fast }
                    }

                    Button {
                        objectName: "historyWear-" + row.index
                        size: "sm"
                        iconName: "shirt"
                        // Narrow, the button gives its words to the row; the menu still says Wear.
                        text: body.width >= 380 ? qsTr("Wear") : ""
                        tip: qsTr("Put this skin on your account")
                        visible: !row.wearing
                        enabled: Wardrobe.signedIn && !Wardrobe.applying && !Wardrobe.loading
                        busy: Wardrobe.applying && panel.selectedKey === row.key
                        onClicked: panel.wearRequested(row.key)
                    }
                    IconButton {
                        id: moreButton
                        objectName: "historyMore-" + row.index
                        extent: 30
                        iconName: "ellipsis"
                        tip: qsTr("More")
                        onClicked: panel.menuRequested(row.key, moreButton, moreButton.width - 230, moreButton.height + 4)
                    }
                }

                FocusRing {
                    visible: list.activeFocus && panel.keyNav && row.selected
                    ringRadius: Theme.radiusLg
                }
            }
        }
    }

    Spinner {
        anchors.centerIn: parent
        visible: panel.phase === "loading"
        running: visible
        size: 22
    }

    EmptyState {
        objectName: "historyEmpty"
        width: parent.width
        height: parent.height - 28
        visible: !panel.listed && panel.phase !== "loading"
        iconName: panel.phase === "offline" ? "wifi-off" : panel.phase === "ready" ? "history" : "user-round"
        title: panel.phase === "offline" ? qsTr("Offline accounts have no skin history")
               : panel.phase === "ready" ? qsTr("No skins yet")
               : qsTr("Sign in to see your skin history")
        detail: panel.phase === "offline" ? qsTr("Switch to a Microsoft account to see its skins.")
                : panel.phase === "ready" ? qsTr("Skins you wear show up here.")
                : ""

        Button {
            objectName: "historyEmptyAction"
            visible: panel.phase !== "offline" && panel.phase !== "ready"
            variant: "primary"
            iconName: "log-in"
            text: qsTr("Sign in")
            onClicked: Wardrobe.signIn()
        }
    }
}
