import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "Social.js" as Social

// One pack you share or joined: your role, who is in it, when it last
// changed, whether you are current, and the one thing to do next. For a pack
// you own, a line says how the others are doing: who is behind, who crashed.
Item {
    id: card

    property var pack: null
    // The update button is violet only when it is the best thing to do on the page.
    property bool primary: true

    signal openRequested(string instanceId)

    readonly property var instance: Library.revision >= 0 && pack ? Library.byId(pack.instanceId) : null
    readonly property bool owner: pack !== null && pack.role === "owner"
    // Changes friends suggested that wait for this owner.
    readonly property int suggested: owner && Crew.revision >= 0 ? (Crew.of(pack.packId).open || 0) : 0
    readonly property bool pending: pack !== null && (owner ? pack.changeCount > 0 : pack.updateAvailable)
    readonly property bool working: pack !== null && pack.busy.length > 0
    // Nobody can say that this is the newest version.
    readonly property bool unsure: pack !== null && !owner && (pack.ended || pack.unchecked)
    readonly property bool showHealth: owner && pack !== null && Sharing.capabilities.memberVersions && pack.health.total > 0
    readonly property string healthTone: pack ? Social.healthTone(pack.health) : "good"
    readonly property color healthInk: healthTone === "crashed" ? Theme.danger : healthTone === "behind" ? Theme.warning : Theme.positive

    function manage() {
        if (!pack)
            return
        if (owner)
            ShareFlow.share(instance, "")
        else
            ShareFlow.showUpdate(pack)
    }

    implicitHeight: showHealth ? 132 : 104
    // The card itself is a stop on Tab, and Enter or Space does what a click on it does.
    activeFocusOnTab: true

    Accessible.role: Accessible.Grouping
    Accessible.name: pack ? pack.name : ""
    Accessible.description: !pack ? "" : owner ? qsTr("Shared by you") : pack.ownerName.length > 0 ? qsTr("Shared by %1").arg(pack.ownerName) : qsTr("Shared with you")
    Accessible.onPressAction: card.manage()

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            card.manage()
            event.accepted = true
        }
    }

    HoverHandler {
        id: hover
    }
    TapHandler {
        gesturePolicy: TapHandler.ReleaseWithinBounds
        onTapped: card.manage()
    }

    Rectangle {
        id: plate
        anchors.fill: parent
        anchors.leftMargin: -10
        anchors.rightMargin: -10
        radius: Theme.radiusLg
        color: hover.hovered || card.activeFocus ? Theme.raised : "transparent"

        Behavior on color {
            ColorAnimation { duration: Theme.instant }
        }
        FocusRing {
            visible: card.activeFocus
            ringRadius: Theme.radiusLg
        }
    }

    // The pack's picture as the library shows it. A pack that is not on this PC has none yet.
    InstanceArt {
        id: art
        x: 0
        y: 12
        width: 64
        height: 36
        radius: 6
        decodeSize: Qt.size(384, 216)
        instance: card.instance

        Rectangle {
            visible: card.instance === null
            anchors.fill: parent
            radius: 6
            color: Theme.raised

            Icon {
                anchors.centerIn: parent
                name: "users"
                size: 16
                color: Theme.textDim
            }
        }
    }

    Label {
        anchors.left: art.right
        anchors.leftMargin: 10
        anchors.right: manageButton.left
        anchors.rightMargin: 4
        y: 11
        text: card.pack ? card.pack.name : ""
        role: "strong"
        font.weight: Font.DemiBold
    }

    Row {
        anchors.left: art.right
        anchors.leftMargin: 10
        y: 31
        spacing: 7

        Rectangle {
            width: roleLabel.implicitWidth + 10
            height: 16
            radius: 4
            color: card.owner ? Theme.accentWash : Theme.hover
            anchors.verticalCenter: parent.verticalCenter

            Label {
                id: roleLabel
                anchors.centerIn: parent
                text: card.owner ? qsTr("Owner") : qsTr("Member")
                role: "meta"
                color: card.owner ? Theme.accentText : Theme.textMuted
            }
        }
        Label {
            // Stops short of the button in the corner, which hangs low enough to meet this line.
            width: Math.max(0, Math.min(implicitWidth, manageButton.x - 6 - (art.x + art.width + 10) - (roleLabel.implicitWidth + 10) - 7))
            text: {
                if (!card.pack)
                    return ""
                if (card.owner)
                    return card.pack.lastPush > 0 ? qsTr("Pushed %1").arg(Social.ago(card.pack.lastPush)) : qsTr("Version %1").arg(card.pack.version)
                if (card.pack.ended)
                    return qsTr("Not shared with you any more")
                const by = card.pack.ownerName
                if (card.pack.updateAvailable) {
                    if (card.pack.update.firstInstall)
                        return qsTr("Not downloaded yet")
                    if (card.pack.update.onlyLive === true)
                        return card.pack.update.liveBy.length > 0 ? qsTr("%1 changed it").arg(card.pack.update.liveBy[0]) : qsTr("An update is waiting")
                    if (card.pack.update.pushedAt > 0)
                        return by.length > 0 ? qsTr("%1 pushed %2").arg(by).arg(Social.ago(card.pack.update.pushedAt)) : qsTr("Pushed %1").arg(Social.ago(card.pack.update.pushedAt))
                    return by.length > 0 ? qsTr("%1 pushed an update").arg(by) : qsTr("An update is waiting")
                }
                return by.length > 0 ? qsTr("By %1").arg(by) : qsTr("Joined")
            }
            role: "small"
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    IconButton {
        id: manageButton
        anchors.right: parent.right
        anchors.rightMargin: 0
        y: 8
        extent: 30
        iconName: card.owner ? "users" : "info"
        tip: card.owner ? qsTr("Members and invites") : qsTr("Pack details")
        onClicked: {
            if (card.owner)
                ShareFlow.share(card.instance, "members")
            else
                ShareFlow.showUpdate(card.pack)
        }
    }

    // How the others are doing. Opens the member board.
    T.Button {
        id: healthLine
        objectName: card.pack ? "packHealth-" + card.pack.packId : ""
        visible: card.showHealth
        x: -8
        y: 56
        height: 26
        width: Math.min(card.width + 8, 8 + 13 + 6 + healthText.implicitWidth + 10)
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        onClicked: ShareFlow.share(card.instance, "members")

        Accessible.role: Accessible.Button
        Accessible.name: qsTr("%1. Open the member board").arg(healthText.text)

        contentItem: Item {
            Icon {
                x: 8
                name: card.healthTone === "good" ? "check" : "triangle-alert"
                size: 13
                color: card.healthInk
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                id: healthText
                x: 27
                width: parent.width - 27 - 10
                text: card.pack ? Social.healthLine(card.pack.health) : ""
                role: "small"
                color: card.healthTone === "good" ? Theme.textMuted : card.healthInk
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        background: Rectangle {
            radius: Theme.radius
            color: healthLine.down ? Theme.pressed : healthLine.hovered ? Theme.hover : "transparent"

            Behavior on color {
                ColorAnimation { duration: Theme.instant }
            }

            FocusRing {
                visible: healthLine.visualFocus
            }
        }

        Tip {
            text: qsTr("Who is on which version, and who crashed")
            shown: (healthLine.hovered || healthLine.visualFocus) && !healthLine.down
        }
    }

    FriendAvatarStack {
        id: faces
        x: 0
        anchors.verticalCenter: action.verticalCenter
        people: card.pack ? card.pack.members : []
        limit: 4
        size: 22
    }

    Row {
        anchors.left: faces.right
        anchors.leftMargin: 8
        anchors.right: action.left
        anchors.rightMargin: 8
        anchors.verticalCenter: action.verticalCenter
        spacing: 5
        clip: true

        Icon {
            id: doneMark
            visible: !card.pending && !card.working && !card.unsure && card.suggested === 0
            name: "check"
            size: 13
            color: Theme.positive
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            // Ends before the button with an ellipsis instead of running under it at 960.
            width: Math.max(0, Math.min(implicitWidth, parent.width - (doneMark.visible ? doneMark.width + parent.spacing : 0)))
            text: {
                if (!card.pack)
                    return ""
                if (card.working)
                    return card.pack.progress > 0 ? Math.round(card.pack.progress * 100) + "%" : qsTr("Working")
                if (card.suggested > 0)
                    return qsTr("%Ln suggestions", "", card.suggested)
                if (card.owner)
                    return card.pack.changeCount === 0 ? qsTr("All pushed") : card.pack.changesKnown ? qsTr("%Ln changes", "", card.pack.changeCount) : qsTr("Changes to push")
                return card.pack.updateAvailable && card.pack.update.onlyLive === true ? qsTr("Changes waiting") : card.pack.updateAvailable ? qsTr("Version %1").arg(card.pack.update.version) : card.pack.ownerUploading ? qsTr("Owner is uploading") : card.pack.unchecked ? qsTr("Version %1, not checked").arg(card.pack.version) : qsTr("Version %1").arg(card.pack.version)
            }
            role: "small"
            tabular: true
            color: card.working ? Theme.textMuted : card.pending || card.suggested > 0 ? Theme.accentText : card.unsure ? Theme.textDim : Theme.positive
            anchors.verticalCenter: parent.verticalCenter
        }
    }

    Button {
        id: action
        objectName: card.pack ? "packAction-" + card.pack.packId : ""
        anchors.right: parent.right
        anchors.rightMargin: 0
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 12
        size: "sm"
        variant: card.pending && card.primary ? "primary" : "secondary"
        busy: card.working
        text: card.suggested > 0 ? qsTr("Take a look") : card.owner && card.pending ? qsTr("Push update") : card.pending ? qsTr("Update now") : qsTr("Open")
        onClicked: {
            if (card.suggested > 0)
                ShareFlow.showCrew(card.pack.packId, "changes")
            else if (card.owner && card.pending)
                ShareFlow.share(card.instance, "update")
            else if (card.pending)
                ShareFlow.showUpdate(card.pack)
            else
                card.openRequested(card.pack.instanceId)
        }
    }

    Rectangle {
        visible: card.working
        x: 0
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 4
        height: 2
        radius: 1
        width: parent.width * (card.pack ? card.pack.progress : 0)
        color: Theme.accent
    }
}
