import QtQuick
import Portal
import Portal.Backend
import Portal.Skin
import "Social.js" as Social

// The left of a friend's profile. A linked friend stands on the wardrobe's own
// stage in what they wear now (or in an older skin picked from their history);
// a friend with no Minecraft player linked gets their Modrinth picture and the
// way to link one, instead of an empty stage.
Item {
    id: figure

    property var person: ({})
    property var player: null          // the PlayerProfile
    property var preview: null         // a skin from the history, or null for what they wear now
    property var previewCape: null     // a cape from the history, or null
    property bool wide: false

    signal wideRequested(bool on)
    signal backToNow()

    readonly property bool linked: (person.minecraftUuid || "").length > 0
    // A deleted Modrinth account has nobody behind it to link a player to.
    readonly property bool gone: person.gone === true
    readonly property bool canLink: !gone && Friends.all.length >= 0 && Friends.byId(person.userId || "") !== null
    readonly property var wearing: player ? player.wearing : ({})
    readonly property bool hasSkin: (wearing.file || "").toString().length > 0
    readonly property string displayName: player && player.name.length > 0 ? player.name : (person.minecraftName || person.name || "")
    readonly property url skinFile: preview ? preview.file : hasSkin ? wearing.file : ""
    readonly property bool slim: preview ? preview.slim : hasSkin ? wearing.slim === true : false
    readonly property url capeFile: previewCape ? previewCape.file
                                   : preview ? (preview.capeFile || "")
                                   : player && player.cape.file ? player.cape.file : ""
    readonly property alias stage: stage
    readonly property var recentUnlinked: Friends.recentPlayers.filter(p => !p.friendId || p.friendId.length === 0).slice(0, 6)

    function focusLink() {
        linkName.forceActiveFocus()
    }

    // Another friend: what was typed for the last one goes.
    readonly property string personId: person.userId || ""
    onPersonIdChanged: {
        linkName.text = ""
        linkButton.waiting = false
    }
    // A cape is on the back, so the figure turns round to show it, and back again after.
    onPreviewCapeChanged: {
        if (!figure.linked)
            return
        if (previewCape)
            stage.view.turnTo(204, 10)
        else
            stage.view.resetView()
    }

    // ---- Linked: the stage ------------------------------------------------------------------

    SkinStage {
        id: stage
        objectName: "profileStage"
        visible: figure.linked
        anchors.fill: parent
        skinFile: figure.skinFile
        capeFile: figure.capeFile
        slim: figure.slim
        title: figure.displayName
        worn: false
        busy: false
        wide: figure.wide
        compact: height < 560 || width < 380
        onWideRequested: on => figure.wideRequested(on)
        onPhotoRequested: (size, shape, how) => {
            const tall = Math.max(64, Math.min(4096, size))
            const across = shape === "portrait" ? Math.round(tall * 3 / 4) : tall
            stage.view.takePhoto(across, tall, how)
        }
    }

    Connections {
        target: stage.view
        function onPhotoTaken(image, purpose) {
            if (purpose === "copy") {
                if (Wardrobe.copyPhoto(image))
                    App.toast("success", qsTr("Photo copied"), qsTr("Paste it anywhere. The background is see-through."))
                else
                    App.toast("error", qsTr("The photo could not be taken"), "")
            } else {
                Wardrobe.savePhoto(image, figure.displayName, stage.pose)
            }
        }
    }

    // What the stage is showing when that is not plain: an older look, or why there is no skin yet.
    Rectangle {
        id: pastBar
        objectName: "profilePastBar"
        visible: figure.linked && (figure.preview !== null || figure.previewCape !== null)
        x: 12
        // Under the stage's own tools, so a long date has the width of the stage.
        y: 52
        // Worked out from the words' own length, so the bar and the words never wait on each other.
        readonly property real chrome: 10 + 14 + 8 + 8 + backNow.width + 10
        width: Math.min(parent.width - 24, chrome + pastWords.implicitWidth)
        height: 34
        radius: Theme.radius
        color: Theme.alpha(Theme.window, 0.86)
        border.width: 1
        border.color: Theme.line

        Row {
            id: pastRow
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Icon {
                name: "history"
                size: 14
                color: Theme.accentText
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                id: pastWords
                width: Math.max(0, Math.min(implicitWidth, pastBar.width - pastBar.chrome))
                anchors.verticalCenter: parent.verticalCenter
                text: figure.previewCape ? qsTr("Cape worn until %1").arg(Social.day(figure.previewCape.last))
                    : figure.preview ? (figure.preview.current ? qsTr("The skin they wear now") : qsTr("Worn until %1").arg(Social.day(figure.preview.last)))
                    : ""
                role: "small"
                color: Theme.text
            }
            Button {
                id: backNow
                objectName: "profileBackToNow"
                size: "sm"
                variant: "ghost"
                iconName: "undo-2"
                text: qsTr("Now")
                tip: qsTr("Back to what they wear now")
                anchors.verticalCenter: parent.verticalCenter
                onClicked: figure.backToNow()
            }
        }
    }

    Row {
        visible: figure.linked && !pastBar.visible && note.text.length > 0
        x: 16
        y: 16
        spacing: 8
        height: 22

        Spinner {
            visible: figure.player !== null && (figure.player.status === "asking" || figure.player.status === "queued")
            size: 14
            running: visible
            anchors.verticalCenter: parent.verticalCenter
        }
        Icon {
            visible: !figure.hasSkin && figure.player !== null && figure.player.status !== "asking" && figure.player.status !== "queued"
            name: figure.player && figure.player.status === "offline" ? "wifi-off" : figure.player && figure.player.status === "limited" ? "hourglass" : "circle-alert"
            size: 14
            color: Theme.textDim
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            id: note
            width: Math.min(implicitWidth, figure.width - 200)
            anchors.verticalCenter: parent.verticalCenter
            role: "small"
            color: Theme.textMuted
            text: {
                if (!figure.player)
                    return ""
                const s = figure.player.status
                if (figure.hasSkin)
                    return figure.wearing.fallback && !figure.preview ? qsTr("Wears the default skin") : ""
                if (s === "asking" || s === "queued")
                    return qsTr("Getting their skin from Minecraft")
                // The notice beside the figure says it, with a way to try again; here the icon is enough.
                if (s === "offline")
                    return ""
                if (s === "limited")
                    return qsTr("Minecraft asked Portal to wait")
                if (s === "missing")
                    return qsTr("Minecraft has no player with this UUID")
                if (s === "failed")
                    return qsTr("Their skin could not be read")
                return ""
            }
        }
    }

    // ---- Not linked: who they are on Modrinth, and how to link them ---------------------------

    Rectangle {
        id: unlinked
        objectName: "profileUnlinked"
        visible: !figure.linked
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.sunken
        border.width: 1
        border.color: Theme.line

        Column {
            id: ask
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 360)
            spacing: 14

            Item {
                width: parent.width
                height: 120

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 112
                    height: 112
                    radius: Theme.radiusLg
                    color: Theme.raised

                    Cover {
                        id: face
                        anchors.fill: parent
                        visible: String(figure.person.avatar || "").length > 0
                        source: figure.person.avatar || ""
                        radius: Theme.radiusLg
                        pixelated: true
                        placeholder: "transparent"
                        decodeSize: Qt.size(224, 224)
                    }
                    Avatar {
                        anchors.centerIn: parent
                        visible: !figure.gone && (!face.visible || !face.ready)
                        size: 72
                        name: figure.person.name || ""
                    }
                    Icon {
                        anchors.centerIn: parent
                        visible: figure.gone
                        name: "ghost"
                        size: 40
                        color: Theme.textDim
                    }
                }
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: figure.gone ? qsTr("Nobody to show") : qsTr("No Minecraft player linked")
                role: "heading"
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: figure.gone ? qsTr("The account behind this friend was deleted, so there is no one to link a Minecraft player to.")
                    : !figure.canLink ? qsTr("Only a friend can be linked to a Minecraft player.")
                    : qsTr("Link the account %1 plays Minecraft on. Their figure stands here then, and Portal keeps the names and skins it sees on them from that day.")
                      .arg(figure.person.name || qsTr("they"))
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
            Row {
                visible: figure.canLink
                width: parent.width
                spacing: 8

                TextField {
                    id: linkName
                    objectName: "profileLinkName"
                    width: parent.width - linkButton.width - 8
                    placeholderText: qsTr("Minecraft username")
                    maximumLength: 16
                    iconName: "user-round"
                    invalid: text.length > 0 && !/^[A-Za-z0-9_]{1,16}$/.test(text)
                    Accessible.name: qsTr("Minecraft username for %1").arg(figure.person.name || "")
                    onAccepted: if (linkButton.enabled) linkButton.clicked()
                }
                Button {
                    id: linkButton
                    objectName: "profileLinkButton"
                    property bool waiting: false
                    variant: "primary"
                    iconName: "link"
                    text: qsTr("Link")
                    busy: waiting
                    enabled: !waiting && /^[A-Za-z0-9_]{1,16}$/.test(linkName.text.trim())
                    onClicked: {
                        waiting = true
                        Friends.linkMinecraft(figure.person.userId, linkName.text.trim(), "")
                    }

                    Connections {
                        target: Friends
                        function onLinkFinished(userId, outcome) {
                            if (userId === figure.person.userId)
                                linkButton.waiting = false
                        }
                    }
                }
            }

            // Players met in your games who are nobody's friend yet: one of them may be this one.
            Column {
                visible: figure.canLink && figure.recentUnlinked.length > 0
                width: parent.width
                spacing: 8
                topPadding: 6

                Label {
                    text: qsTr("Or one of the players seen in your games")
                    role: "group"
                    color: Theme.textMuted
                }
                Flow {
                    width: parent.width
                    spacing: 6

                    Repeater {
                        model: figure.recentUnlinked

                        Button {
                            required property var modelData
                            objectName: "profileLinkSeen-" + modelData.name
                            size: "sm"
                            variant: "secondary"
                            text: modelData.name
                            tip: qsTr("Seen in %1, %2").arg(modelData.instance).arg(Social.ago(modelData.lastSeen))
                            onClicked: Friends.linkMinecraft(figure.person.userId, modelData.name, modelData.uuid)
                        }
                    }
                }
            }
        }
    }
}
