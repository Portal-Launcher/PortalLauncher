import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// What waits for you, by what you would do about it: answer, fix, update, or just know.
// More than three alike are one row that opens in place. Each row says what it is and leads
// to where it is dealt with; Portal's own update is dealt with right here.
Popover {
    id: pop

    readonly property bool friendsOn: App.pages.indexOf("friends") >= 0 && Friends.signedIn
    // The rows by key. The list holds only the keys, so a row that stays keeps its place, its
    // focus and its hover while others come and go around it.
    property var byKey: ({})

    title: qsTr("Notifications")
    width: 384

    function sync() {
        const rows = Notices.rows
        const next = {}
        for (const row of rows)
            next[row.key] = row
        // Rows on their way out are still drawn from what they said last.
        byKey = Object.assign({}, byKey, next)
        for (let i = keys.count - 1; i >= 0; i--) {
            if (next[keys.get(i).key] === undefined)
                keys.remove(i)
        }
        for (let i = 0; i < rows.length; i++) {
            if (i < keys.count && keys.get(i).key === rows[i].key)
                continue
            let from = -1
            for (let j = i + 1; j < keys.count; j++) {
                if (keys.get(j).key === rows[i].key) {
                    from = j
                    break
                }
            }
            if (from >= 0)
                keys.move(from, i, 1)
            else
                keys.insert(i, { key: rows[i].key })
        }
    }

    onAboutToShow: {
        keys.clear()
        byKey = {}
        sync()
        list.positionViewAtBeginning()
    }
    // Seen once it is there to be read; the marks beside the new ones stay for as long as it is open.
    onOpened: Notices.see()
    onClosed: keys.clear()

    ListModel {
        id: keys
    }
    Connections {
        target: Notices
        enabled: pop.visible
        function onChanged() {
            pop.sync()
            // What comes in while the list is open is read there, and not said on a card as well.
            if (pop.opened && Notices.unseen > 0 && Qt.application.state === Qt.ApplicationActive)
                Notices.see()
        }
    }

    Column {
        width: parent.width

        // Only built while the popover is open, like the rows.
        Loader {
            id: portalNotice
            active: pop.visible
            width: parent.width
            visible: item !== null && item.shown
            sourceComponent: PortalUpdateNotice {}
        }
        Rectangle {
            visible: portalNotice.visible && list.visible
            x: 16
            width: parent.width - 32
            height: 1
            color: Theme.line
        }

        ListView {
            id: list
            objectName: "notificationsList"
            visible: count > 0
            width: parent.width
            height: Math.min(contentHeight + topMargin + bottomMargin, 420)
            topMargin: 4
            bottomMargin: 6
            clip: true
            interactive: contentHeight + topMargin + bottomMargin > height
            model: keys
            activeFocusOnTab: true
            keyNavigationEnabled: true
            // The first thing that can be pressed, not a heading.
            onActiveFocusChanged: if (activeFocus && currentItem && currentItem.heading) incrementCurrentIndex()

            ScrollBar.vertical: ScrollBar {}

            add: Transition {
                // Not for what is there from the start: rows are not moved while they fade in, and end up on each other.
                enabled: pop.opened
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.normal }
            }
            remove: Transition {
                NumberAnimation { property: "opacity"; to: 0; duration: Theme.fast }
            }
            displaced: Transition {
                NumberAnimation { property: "y"; duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                NumberAnimation { property: "opacity"; to: 1; duration: Theme.fast }
            }

            delegate: Item {
                id: row

                required property string key
                required property int index
                readonly property var notice: pop.byKey[key] || ({})
                readonly property bool heading: notice.type === "head"
                readonly property bool fold: notice.type === "fold"
                readonly property bool inside: notice.inside === true
                // New when the list came up; it does not go out under the reader's eyes.
                property bool fresh: false
                readonly property bool canPutAway: !heading && !fold && notice.act !== "answer"
                readonly property bool current: ListView.isCurrentItem && list.activeFocus
                readonly property string when: notice.at > 0 && !fold && notice.act !== "update" ? Format.ago(notice.at) : ""

                function press() {
                    if (heading)
                        return
                    if (fold && notice.foldedPage.length === 0) {
                        Notices.unfold(notice.fold)
                        return
                    }
                    pop.close()
                    if (fold)
                        App.navigateRequested(notice.foldedPage, notice.foldedArgs)
                    else
                        Notices.open(key)
                }
                function putAway() {
                    if (canPutAway)
                        Notices.putAway(key)
                }

                Component.onCompleted: fresh = notice.fresh === true

                width: list.width
                height: heading ? 38 : Math.max(56, words.implicitHeight + 22)

                Keys.onReturnPressed: press()
                Keys.onEnterPressed: press()
                Keys.onSpacePressed: fold ? Notices.unfold(notice.fold) : press()
                Keys.onDeletePressed: putAway()

                Accessible.role: heading ? Accessible.Heading : Accessible.ListItem
                Accessible.name: heading ? notice.title : [notice.title, notice.detail, when, fresh ? qsTr("New") : ""].filter(t => String(t).length > 0).join(", ")
                Accessible.onPressAction: press()

                Label {
                    visible: row.heading
                    x: 16
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 6
                    width: parent.width - 32
                    text: row.heading ? row.notice.title : ""
                    role: "group"
                    color: Theme.textDim
                }

                Item {
                    visible: !row.heading
                    anchors.fill: parent
                    anchors.leftMargin: row.inside ? 18 : 0

                    HoverHandler {
                        id: hover
                    }
                    TapHandler {
                        onTapped: row.press()
                    }

                    Rectangle {
                        x: 6
                        width: parent.width - 12
                        height: parent.height
                        radius: Theme.radius
                        color: hover.hovered ? Theme.hover : "transparent"

                        FocusRing {
                            visible: row.current
                            anchors.margins: -1
                        }
                    }
                    // A person their face or their initial, an instance its picture, the rest a sign.
                    Loader {
                        x: 18
                        anchors.verticalCenter: parent.verticalCenter
                        width: 32
                        height: 32
                        active: !row.heading
                        sourceComponent: String(row.notice.person || "").length > 0 ? personMark : String(row.notice.image || "").length > 0 ? pictureMark : plainMark

                        Component {
                            id: pictureMark
                            Rectangle {
                                radius: 8
                                color: Theme.sunken

                                Image {
                                    anchors.fill: parent
                                    anchors.margins: 4
                                    source: row.notice.image
                                    sourceSize: Qt.size(64, 64)
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                }
                            }
                        }
                        Component {
                            id: plainMark
                            Rectangle {
                                readonly property bool fix: row.notice.act === "fix"
                                radius: 8
                                color: fix ? Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.14) : Theme.accentWash

                                Icon {
                                    anchors.centerIn: parent
                                    name: String(row.notice.icon || "").length > 0 ? row.notice.icon : row.notice.act === "update" ? "refresh-cw" : parent.fix ? "triangle-alert" : "info"
                                    size: 16
                                    color: parent.fix ? Theme.warning : Theme.accentText
                                }
                            }
                        }
                        Component {
                            id: personMark
                            Avatar {
                                name: row.notice.person
                                image: row.notice.image || ""
                                size: 32
                            }
                        }
                    }
                    Column {
                        id: words
                        x: 62
                        anchors.verticalCenter: parent.verticalCenter
                        // From the buttons themselves: where their row stands is only known after the list has laid itself out.
                        width: parent.width - x - 10 - buttons.anchors.rightMargin - (away.visible ? away.extent : 0) - (away.visible && lead.visible ? buttons.spacing : 0) - (lead.visible ? lead.implicitWidth : 0) - (more.visible ? more.extent + buttons.spacing : 0)
                        spacing: 2

                        Label {
                            width: parent.width
                            text: row.heading ? "" : row.notice.title || ""
                            role: "strong"
                            // What came since the list was last open stands out; what was seen steps back.
                            font.weight: row.fresh ? Font.DemiBold : Font.Medium
                            color: row.fresh ? Theme.text : Theme.textMuted
                            elide: Text.ElideRight
                            // What it says is often the whole answer. Only a list of names is cut short.
                            wrapMode: row.fold ? Text.NoWrap : Text.WordWrap
                            maximumLineCount: row.fold ? 1 : 2
                        }
                        Label {
                            visible: text.length > 0
                            width: parent.width
                            text: String(row.notice.detail || "")
                            role: "small"
                            color: Theme.textMuted
                            elide: Text.ElideRight
                            wrapMode: row.fold ? Text.NoWrap : Text.WordWrap
                            maximumLineCount: row.fold ? 1 : 5
                        }
                        // On a line of its own: behind a sentence it read as part of it.
                        Label {
                            visible: text.length > 0
                            width: parent.width
                            text: row.when
                            role: "small"
                            color: Theme.textDim
                            elide: Text.ElideRight
                        }
                    }
                    Row {
                        id: buttons
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        IconButton {
                            id: away
                            objectName: "notificationPutAway"
                            // It keeps its place, so the words beside it do not jump when the pointer comes.
                            visible: row.canPutAway
                            opacity: hover.hovered || row.current || activeFocus ? 1 : 0
                            focusPolicy: Qt.NoFocus
                            extent: 28
                            iconName: "x"
                            iconSize: 13
                            tip: qsTr("Put away")
                            onClicked: row.putAway()

                            Behavior on opacity {
                                NumberAnimation { duration: Theme.fast }
                            }
                        }
                        Button {
                            id: lead
                            objectName: "notificationOpen"
                            visible: text.length > 0
                            focusPolicy: Qt.NoFocus
                            size: "sm"
                            text: row.fold ? qsTr("Show") : row.notice.button || ""
                            Accessible.name: qsTr("%1: %2").arg(text).arg(row.notice.title || "")
                            onClicked: row.press()
                        }
                        // The ones inside, right here.
                        IconButton {
                            id: more
                            objectName: "notificationUnfold"
                            visible: row.fold
                            focusPolicy: Qt.NoFocus
                            extent: 28
                            iconName: "chevron-down"
                            iconSize: 14
                            rotation: row.notice.open === true ? 180 : 0
                            tip: row.notice.open === true ? qsTr("Show less") : qsTr("Show all")
                            onClicked: Notices.unfold(row.notice.fold)

                            Behavior on rotation {
                                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                            }
                        }
                    }
                }
            }
        }

        Item {
            visible: !list.visible && !portalNotice.visible
            width: parent.width
            height: 92

            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 28
                text: qsTr("Nothing waiting")
                role: "strong"
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 50
                text: pop.friendsOn ? qsTr("Invites, updates and what needs a look show up here.") : qsTr("Updates and what needs a look show up here.")
                role: "small"
                color: Theme.textDim
            }
        }
    }
}
