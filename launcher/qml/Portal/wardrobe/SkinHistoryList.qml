import QtQuick
import Portal
import Portal.Backend

// The skins the account has worn, newest first, a row each. Only the rows on
// screen exist and each figure is a still drawn off the GUI thread, so a long
// history scrolls like a short one. The picked row opens to say exactly where
// its entry came from.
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
    signal fillRequested()

    function reveal(key) {
        if (!history)
            return
        const row = history.indexOfKey(key)
        if (row < 0)
            return
        list.positionViewAtIndex(row, ListView.Contain)
        // A picked row grows to say where it came from; once it has, it is brought fully into view.
        Qt.callLater(() => list.positionViewAtIndex(row, ListView.Contain))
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
            text: qsTr("The history file was damaged and could not be read, so a new one was started. The old one is kept beside it as %1.")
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
        // Rows are not reused: the picked one is taller, and a spare kept where a taller row was
        // would lie half over two others. A row is light enough to make as it scrolls in.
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

        // True when the keyboard is on `item` or inside it.
        function holds(item, focused) {
            for (let p = focused; p; p = p.parent) {
                if (p === item)
                    return true
            }
            return false
        }

        Keys.onPressed: event => {
            panel.keyNav = true
            const at = panel.history.indexOfKey(panel.selectedKey)
            const vertical = event.key === Qt.Key_Up || event.key === Qt.Key_Down
            // On a row's buttons or the one under the list, Up and Down come back to the rows;
            // on a row's button the menu key is the row's too, and the rest of the keys are the button's.
            const focused = list.Window.activeFocusItem
            if (focused && focused !== list) {
                const fromFooter = list.footerItem !== null && list.holds(list.footerItem, focused)
                if (!vertical && (event.key !== Qt.Key_Menu || fromFooter))
                    return
                list.forceActiveFocus()
                if (fromFooter) {
                    event.accepted = true
                    return
                }
            }
            // Past the first row Up is not taken, so it reaches the bar above; past the last, Down
            // goes to the way of bringing older skins in, when it is there.
            if (event.key === Qt.Key_Up && at === 0)
                return
            if (event.key === Qt.Key_Down && at >= 0 && at === panel.history.count - 1) {
                if (list.footerItem && list.footerItem.height > 0) {
                    list.footerItem.focusButton()
                    list.positionViewAtEnd()
                    event.accepted = true
                }
                return
            }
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

        header: Column {
            width: list.width
            bottomPadding: 6

            Label {
                x: 8
                width: parent.width - 16
                text: qsTr("This list stays on this PC. Portal adds a skin each time it sees %1 wearing one. The skins on your profile are a list of their own.").arg(panel.who)
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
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

        footer: Item {
            width: list.width
            height: invite.visible ? invite.height + 16 : 0

            function focusButton() {
                lookButton.forceActiveFocus(Qt.TabFocusReason)
            }

            // Until something from before is in, the way to bring it in stays at the end of the list.
            Rectangle {
                id: invite
                objectName: "historyInvite"
                x: 8
                y: 12
                width: parent.width - 16
                height: inviteWords.implicitHeight + 24
                visible: panel.history !== null && panel.history.witnessed === panel.history.count
                radius: Theme.radiusLg
                color: "transparent"
                border.width: 1
                border.color: Theme.line

                Column {
                    id: inviteWords
                    x: 14
                    y: 12
                    width: parent.width - 28 - lookButton.width - 12
                    spacing: 2

                    Label {
                        width: parent.width
                        text: qsTr("Add older skins")
                        role: "strong"
                    }
                    Label {
                        width: parent.width
                        text: qsTr("Portal's skins folder and other launchers on this PC may have some. They're added without dates.")
                        role: "small"
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                    }
                }
                Button {
                    id: lookButton
                    objectName: "historyLookFooter"
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    iconName: "search"
                    text: qsTr("Look on this PC")
                    onClicked: panel.fillRequested()
                    // Up goes back to the rows. A controller's arrows come to the button alone.
                    property bool padArrows: true
                    Keys.onUpPressed: event => {
                        list.forceActiveFocus()
                        event.accepted = true
                    }
                }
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
                    // The first two lines stop short of the buttons; the rest run under where they would be.
                    readonly property real beside: width - actions.width - 6

                    Row {
                        width: words.beside
                        spacing: 8

                        Label {
                            id: titleLabel
                            width: Math.min(implicitWidth, parent.width - (worn.visible ? worn.width + 8 : 0))
                            text: row.title
                            role: "strong"
                            elide: Text.ElideRight
                        }
                        Rectangle {
                            id: worn
                            visible: row.wearing
                            anchors.verticalCenter: titleLabel.verticalCenter
                            width: wornText.implicitWidth + 14
                            height: 20
                            radius: 10
                            color: Theme.alpha(Theme.positive, 0.14)

                            Label {
                                id: wornText
                                anchors.centerIn: parent
                                text: qsTr("Wearing")
                                role: "meta"
                                color: Theme.positive
                            }
                        }
                    }
                    Label {
                        width: words.beside
                        text: row.detail
                        role: "small"
                        color: Theme.textMuted
                        elide: Text.ElideRight
                    }
                    Label {
                        width: parent.width
                        text: {
                            // Picked, where it was seen stands under this in full.
                            const bits = row.selected ? [] : row.sources.map(s => s.label)
                            bits.push(row.slim ? qsTr("Slim arms") : qsTr("Classic arms"))
                            if (row.legacy)
                                bits.push(qsTr("Old 64 by 32 layout"))
                            if (row.shelfSkinId !== "")
                                bits.push(qsTr("In your wardrobe"))
                            return bits.join(", ")
                        }
                        role: "meta"
                        color: Theme.textDim
                        elide: Text.ElideRight
                    }
                    // Picked: where it came from, in full.
                    Column {
                        width: parent.width
                        visible: row.selected
                        topPadding: 4
                        spacing: 2

                        Repeater {
                            model: row.selected ? row.sources : []

                            Label {
                                required property var modelData
                                width: words.width
                                text: modelData.full
                                role: "small"
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                elide: Text.ElideNone
                            }
                        }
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
               : panel.phase === "ready" ? qsTr("No skins in the history yet")
               : qsTr("Sign in to keep a history of your skins")
        detail: panel.phase === "offline" ? qsTr("An offline account has no skin on Minecraft's servers, so there is nothing to keep. Switch to a Microsoft account to see the skins it wore.")
                : panel.phase === "ready" ? qsTr("From now on Portal adds each skin it sees %1 wearing. You can also add older ones from Portal's skins folder and other launchers on this PC.").arg(panel.who)
                : qsTr("Portal saves the skins your Microsoft account wears in a list on this PC.")

        Button {
            objectName: "historyEmptyAction"
            visible: panel.phase !== "offline"
            variant: "primary"
            iconName: panel.phase === "ready" ? "search" : "log-in"
            text: panel.phase === "ready" ? qsTr("Look on this PC") : qsTr("Sign in")
            onClicked: panel.phase === "ready" ? panel.fillRequested() : Wardrobe.signIn()
        }
    }
}
