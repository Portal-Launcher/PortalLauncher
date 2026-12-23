import QtQuick
import Portal
import Portal.Backend

// Left column: where you are, what you have pinned, who you are.
Item {
    id: sidebar

    property string current: "home"
    property bool compact: false

    signal navigate(string page)
    signal openInstance(var instance)
    signal accountRequested()
    // Your own profile, from the chip's menu.
    signal profileRequested()
    // The account cannot play: start signing it in (an empty id adds a new one).
    signal signInRequested(string accountId)

    // Only the pages that have a backend yet (App.pages).
    readonly property var destinations: [
        { page: "home", label: qsTr("Home"), icon: "house", shortcut: "Ctrl 1" },
        { page: "library", label: qsTr("Library"), icon: "library-big", shortcut: "Ctrl 2" },
        { page: "discover", label: qsTr("Discover"), icon: "compass", shortcut: "Ctrl 3" },
        { page: "wardrobe", label: qsTr("Wardrobe"), icon: "shirt", shortcut: "Ctrl 4" },
        { page: "friends", label: qsTr("Friends"), icon: "users", shortcut: "Ctrl 5" },
        { page: "stats", label: qsTr("Statistics"), icon: "chart-column", shortcut: "Ctrl 6" }
    ].filter(d => App.pages.indexOf(d.page) >= 0)
    readonly property int currentIndex: {
        for (let i = 0; i < destinations.length; i++) {
            if (destinations[i].page === current)
                return i
        }
        return -1
    }

    // The width it is sliding to. What sits beside the column lays out for this
    // at once, and only the column itself slides.
    readonly property real targetWidth: compact ? 68 : 236
    readonly property bool animating: widthAnimation.running

    width: targetWidth

    // Not while the window is still finding its size: the column is simply there
    // in the first frame, and slides only when somebody folds it.
    property bool placed: false
    Component.onCompleted: Qt.callLater(() => placed = true)

    Behavior on width {
        enabled: sidebar.placed
        NumberAnimation {
            id: widthAnimation
            duration: Theme.slow
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.emphasized
        }
    }

    // Brand
    Item {
        id: brand
        width: parent.width
        height: 60

        Image {
            id: logo
            x: sidebar.compact ? 18 : 16
            anchors.verticalCenter: parent.verticalCenter
            width: 32
            height: 32
            source: "../images/logo-128.png"
            sourceSize: Qt.size(64, 64)
            mipmap: true

            Behavior on x {
                enabled: sidebar.placed
                NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }
        }
        Label {
            x: 58
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: 1
            text: "Portal"
            role: "display"
            font.pixelSize: 22
            font.letterSpacing: 1.2
            opacity: sidebar.compact ? 0 : 1

            Behavior on opacity {
                NumberAnimation { duration: Theme.fast }
            }
        }
    }

    // Destinations
    Item {
        id: nav
        y: 66
        x: 10
        width: parent.width - 20
        height: navColumn.height

        // The marker slides to whichever page is open.
        Rectangle {
            visible: sidebar.currentIndex >= 0
            y: sidebar.currentIndex * 40
            width: parent.width
            height: 38
            radius: Theme.radius
            color: Theme.hover

            Behavior on y {
                NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
            }

            Rectangle {
                x: -10
                anchors.verticalCenter: parent.verticalCenter
                width: 3
                height: 18
                radius: 1.5
                color: Theme.accent
            }
        }

        Column {
            id: navColumn
            width: parent.width
            spacing: 2

            Repeater {
                model: sidebar.destinations

                NavItem {
                    required property var modelData
                    required property int index
                    objectName: "nav-" + modelData.page
                    width: navColumn.width
                    text: modelData.label
                    iconName: modelData.icon
                    shortcut: modelData.shortcut
                    compact: sidebar.compact
                    current: sidebar.currentIndex === index
                    badge: modelData.page === "library" && Library.count > 0 ? String(Library.count) : ""
                    onClicked: sidebar.navigate(modelData.page)
                }
            }
        }
    }

    // Pinned instances
    Label {
        id: pinnedTitle
        visible: !sidebar.compact && Library.pinned.length > 0
        x: 22
        y: nav.y + nav.height + 26
        text: qsTr("Pinned")
        role: "group"
        color: Theme.textMuted
    }
    Rectangle {
        visible: sidebar.compact && Library.pinned.length > 0
        x: 20
        y: nav.y + nav.height + 16
        width: parent.width - 40
        height: 1
        color: Theme.line
    }

    ListView {
        id: pinnedList
        x: 10
        y: nav.y + nav.height + (sidebar.compact ? 28 : 48)
        width: parent.width - 20
        height: Math.max(0, Math.min(contentHeight, footer.y - y - 12))
        clip: true
        spacing: 2
        interactive: contentHeight > height
        model: Library.pinned

        ScrollBar.vertical: ScrollBar {}

        delegate: Item {
            id: pin

            required property var modelData
            required property int index

            width: pinnedList.width
            height: 40
            activeFocusOnTab: true

            Accessible.role: Accessible.Button
            Accessible.name: modelData.name
            Accessible.description: qsTr("Pinned instance. Enter opens it.")
            Accessible.onPressAction: sidebar.openInstance(pin.modelData)

            Keys.onReturnPressed: sidebar.openInstance(pin.modelData)
            Keys.onEnterPressed: sidebar.openInstance(pin.modelData)
            Keys.onSpacePressed: sidebar.openInstance(pin.modelData)
            onActiveFocusChanged: if (activeFocus) pinnedList.positionViewAtIndex(index, ListView.Contain)

            HoverHandler {
                id: pinHover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                onTapped: sidebar.openInstance(pin.modelData)
            }
            FocusRing {
                visible: pin.activeFocus
                ringRadius: Theme.radius
            }

            Rectangle {
                anchors.fill: parent
                radius: Theme.radius
                color: pinHover.hovered ? Theme.raised : "transparent"
            }
            Rectangle {
                x: sidebar.compact ? Math.round((parent.width - width) / 2) : 8
                anchors.verticalCenter: parent.verticalCenter
                width: 28
                height: 28
                radius: 7
                // A hint of the cover behind the icon, so a pinned instance reads like its card.
                color: pin.modelData.coverColor.a > 0 ? Theme.mix(Theme.surface, pin.modelData.coverColor, 0.3) : Theme.surface

                Image {
                    anchors.fill: parent
                    anchors.margins: 3
                    source: pin.modelData.icon
                    sourceSize: Qt.size(48, 48)
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
                // The lit line, as under a cover.
                LaunchLine {
                    y: parent.height + 1
                    width: parent.width
                    height: 2
                    instance: pin.modelData
                    stays: true
                }
            }
            Label {
                visible: !sidebar.compact
                x: 46
                width: parent.width - x - (pinHover.hovered || pin.modelData.launching || pin.modelData.running ? 40 : 8)
                anchors.verticalCenter: parent.verticalCenter
                text: pin.modelData.name
                role: "small"
                font.weight: Font.Medium
                color: pinHover.hovered ? Theme.text : Theme.textMuted
            }
            Loader {
                active: !sidebar.compact && (pinHover.hovered || pin.modelData.launching || pin.modelData.running)
                anchors.right: parent.right
                anchors.rightMargin: 5
                anchors.verticalCenter: parent.verticalCenter
                sourceComponent: PlayButton {
                    instance: pin.modelData
                    extent: 28
                }
            }
            Tip {
                text: sidebar.compact ? pin.modelData.name : ""
                shown: pinHover.hovered && sidebar.compact
                side: "right"
            }
        }
    }

    // Settings and account
    Column {
        id: footer
        x: 10
        width: parent.width - 20
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 10
        spacing: 2

        NavItem {
            objectName: "nav-settings"
            width: parent.width
            text: qsTr("Settings")
            iconName: "settings"
            shortcut: "Ctrl ,"
            compact: sidebar.compact
            current: sidebar.current === "settings"
            background: Rectangle {
                radius: Theme.radius
                color: parent.current ? Theme.hover : parent.hovered ? Theme.raised : "transparent"
            }
            onClicked: sidebar.navigate("settings")
        }

        Item {
            width: 1
            height: 6
        }

        Item {
            id: account
            objectName: "accountChip"
            width: parent.width
            height: 52

            activeFocusOnTab: true

            // No account, or the default one's sign-in ran out: Play cannot start, so the chip
            // says so and a press goes straight to signing in.
            readonly property var block: Library.playBlock ? Library.playBlock : ({})
            readonly property bool needsSignIn: block.word !== undefined && block.word.length > 0

            readonly property bool several: Accounts.all.length > 1
            // Friends and the profile are the Portal account of whoever is the default, so that is said with the switch.
            function switchTo(one) {
                if (one.status === "expired") {
                    sidebar.signInRequested(one.accountId)
                    return
                }
                if (one.active)
                    return
                Accounts.setDefault(one.accountId)
                const playing = Library.all.some(i => i.running || i.launching)
                App.toast("success", qsTr("%1 plays now").arg(one.name),
                          (People.available ? qsTr("Friends and your profile are %1's too.").arg(one.name) : "")
                          + (playing ? (People.available ? " " : "") + qsTr("The game that is open keeps its account.") : ""))
            }
            function press() {
                if (needsSignIn)
                    sidebar.signInRequested(block.accountId || "")
                else if (People.available)
                    sidebar.profileRequested()
                else
                    sidebar.accountRequested()
            }

            Accessible.role: Accessible.Button
            Accessible.name: needsSignIn ? qsTr("Account: %1").arg(block.title) : qsTr("Account: %1").arg(Accounts.active ? Accounts.active.name : qsTr("not signed in"))
            Accessible.description: People.available && !needsSignIn ? qsTr("Opens your profile") : ""
            Accessible.onPressAction: press()

            Keys.onReturnPressed: press()
            Keys.onEnterPressed: press()
            Keys.onSpacePressed: press()

            // The face opens your profile; who plays, and the settings behind both, are at the arrow.
            Menu {
                id: menu
                objectName: "accountChipMenu"
                // Above the chip: bound, because a menu has no height before it was open once.
                y: -height - 6

                // Who plays, in one press. An expired sign-in is renewed instead.
                Instantiator {
                    model: Accounts.all.length > 1 ? Accounts.all : []
                    delegate: MenuItem {
                        required property var modelData
                        readonly property bool expired: modelData.status === "expired"
                        objectName: "chipAccount-" + modelData.name
                        text: expired ? qsTr("%1, sign in again").arg(modelData.name) : modelData.name
                        checkable: !expired
                        checked: modelData.active
                        iconName: expired ? "log-in" : ""
                        onTriggered: {
                            checked = Qt.binding(() => modelData.active)
                            // Once the menu is done with this row: the list is built anew by the switch.
                            Qt.callLater(account.switchTo, modelData)
                        }
                    }
                    onObjectAdded: (index, object) => menu.insertItem(index, object)
                    onObjectRemoved: (index, object) => menu.removeItem(object)
                }
                MenuSeparator {
                    visible: Accounts.all.length > 1
                    height: visible ? implicitHeight : 0
                }
                MenuItem {
                    visible: People.available
                    objectName: "chipProfile"
                    text: qsTr("Your profile")
                    iconName: "user-round"
                    onTriggered: sidebar.profileRequested()
                }
                MenuItem {
                    objectName: "chipAccounts"
                    text: qsTr("Accounts and connections")
                    iconName: "settings"
                    onTriggered: sidebar.accountRequested()
                }
            }

            HoverHandler {
                id: accountHover
                cursorShape: Qt.PointingHandCursor
            }
            TapHandler {
                onTapped: account.press()
            }
            TapHandler {
                enabled: People.available || account.several
                acceptedButtons: Qt.RightButton
                onTapped: menu.open()
            }

            Rectangle {
                anchors.fill: parent
                radius: Theme.radiusLg
                color: accountHover.hovered ? Theme.hover : Theme.surface
                border.width: 1
                border.color: account.needsSignIn ? Theme.alpha(Theme.warning, 0.5) : Theme.line

                Behavior on color {
                    ColorAnimation { duration: Theme.fast }
                }
            }
            // Friends see this account and can join it: Portal's own service has it signed in now.
            readonly property bool here: Accounts.active !== null && Together.available && Together.enabled && Together.online
            // The account as its own figure, head and shoulders from its skin; the
            // face, or its first letter, until that is drawn or when there is no skin.
            readonly property var skin: Accounts.active && Busts.revision >= 0 ? Busts.account(Accounts.active.profileId) : ({})

            Avatar {
                id: avatar
                x: sidebar.compact ? Math.round((parent.width - width) / 2) : 9
                anchors.verticalCenter: parent.verticalCenter
                size: 34
                name: Accounts.active ? Accounts.active.name : ""
                image: Accounts.active && Accounts.active.head ? Accounts.active.head : ""
                opacity: figure.ready ? 0 : 1
            }
            Bust {
                id: figure
                x: avatar.x - 3
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 1
                size: 44
                file: account.skin.file ?? ""
                slim: account.skin.slim === true
            }
            // Narrow, there is no line of words to say it: the sign-in arrow stands on the corner instead.
            Rectangle {
                visible: account.needsSignIn && sidebar.compact
                x: avatar.x + avatar.width - width + 5
                y: avatar.y + avatar.height - height + 5
                width: 18
                height: 18
                radius: 5
                color: Theme.raised

                Icon {
                    anchors.centerIn: parent
                    name: "log-in"
                    size: 12
                    color: Theme.warning
                }
            }
            FocusRing {
                visible: account.activeFocus
                ringRadius: Theme.radiusLg
            }
            Column {
                visible: !sidebar.compact
                x: 53
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 30
                spacing: 1

                Label {
                    width: parent.width
                    text: Accounts.active ? Accounts.active.name : qsTr("Sign in")
                    role: "strong"
                    font.weight: Font.DemiBold
                }
                Label {
                    width: parent.width
                    text: account.needsSignIn ? account.block.word : account.here ? (Together.prefs.presence === "nobody" ? qsTr("Hidden from friends") : qsTr("Online")) : Accounts.active ? qsTr("%1 account").arg(Accounts.active.kind) : qsTr("Add a Minecraft account")
                    role: "caption"
                    color: account.needsSignIn ? Theme.warning : Theme.textDim
                }
            }
            IconButton {
                objectName: "accountChipArrow"
                visible: !sidebar.compact && (account.several || (People.available && !account.needsSignIn))
                anchors.right: parent.right
                anchors.rightMargin: 5
                anchors.verticalCenter: parent.verticalCenter
                extent: 30
                iconName: "chevrons-up-down"
                iconSize: 14
                tip: qsTr("Accounts")
                onClicked: menu.open()
            }
            Icon {
                visible: !sidebar.compact && !account.several && (!People.available || account.needsSignIn)
                anchors.right: parent.right
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                name: account.needsSignIn ? "log-in" : "chevrons-up-down"
                size: 14
                color: account.needsSignIn ? Theme.warning : Theme.textDim
            }
            Tip {
                text: account.needsSignIn ? account.block.detail : ""
                shown: accountHover.hovered && account.needsSignIn
                side: "right"
            }
        }
    }
}
