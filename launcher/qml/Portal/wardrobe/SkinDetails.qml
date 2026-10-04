import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Everything about the skin on the stage: its name, arm style, cape, and the
// button that puts it on the account.
Item {
    id: details

    property var skin: null            // a saved skin, or null while the stage shows the account's own
    property bool slim: false
    property string capeId: ""
    // idle, busy, done, failed, blocked, signedOut, loading, unsaved, none
    property string wearState: "idle"
    property bool compact: false
    property string wearLabel: qsTr("Wear this skin")

    signal armStylePicked(bool slim)
    signal capePicked(string capeId)
    signal wearRequested()
    signal editRequested()
    signal menuRequested(Item item, real x, real y)
    signal saveCurrentRequested()
    signal signInRequested()

    readonly property bool loading: wearState === "loading"
    readonly property string heading: {
        if (skin)
            return skin.name
        if (wearState === "unsaved")
            return qsTr("Your current skin")
        if (wearState === "signedOut")
            return qsTr("No account signed in")
        return qsTr("Nothing to show yet")
    }
    readonly property string caption: {
        if (skin) {
            const from = ({
                "account": qsTr("From your account"),
                "file": qsTr("From a file"),
                "player": qsTr("From a player"),
                "url": qsTr("From a link"),
                "editor": qsTr("Made in the editor"),
                "copy": qsTr("A copy")
            })[skin.origin] || ""
            const when = qsTr("Added %1").arg(Format.ago(skin.added))
            return from.length > 0 ? from + "  /  " + when : when
        }
        if (wearState === "unsaved")
            return qsTr("On your account, not in your wardrobe")
        if (wearState === "signedOut")
            return qsTr("Sign in to see and change your skin")
        return qsTr("Add a skin to get started")
    }
    readonly property var capeChoices: [{ capeId: "", name: qsTr("No cape"), file: "" }].concat(Wardrobe.capes)

    implicitHeight: column.implicitHeight

    Column {
        id: column
        width: parent.width

        Item {
            width: parent.width
            height: Math.max(38, names.implicitHeight)

            Column {
                id: names
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.rightMargin: actions.visible ? actions.width + 12 : 0
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                visible: !details.loading

                Label {
                    width: parent.width
                    text: details.heading
                    role: "title"
                }
                // One line when it fits. When it does not, the origin and the date take a line each.
                Label {
                    width: parent.width
                    text: captionWidth.implicitWidth <= width ? details.caption : details.caption.replace("  /  ", "\n")
                    role: "meta"
                    color: Theme.textDim
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2

                    Label {
                        id: captionWidth
                        visible: false
                        text: details.caption
                        role: "meta"
                        elide: Text.ElideNone
                    }
                }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 7
                visible: details.loading

                Skeleton { width: 150; height: 14 }
                Skeleton { width: 210; height: 10 }
            }

            Row {
                id: actions
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                visible: details.skin !== null

                Button {
                    objectName: "detailsEdit"
                    iconName: "pencil"
                    text: qsTr("Edit")
                    tip: qsTr("Paint on this skin")
                    onClicked: details.editRequested()
                }
                IconButton {
                    id: more
                    objectName: "detailsMore"
                    iconName: "ellipsis"
                    tip: qsTr("More")
                    onClicked: details.menuRequested(more, more.width - 190, more.height + 6)
                }
            }
        }

        Item { width: 1; height: details.compact ? 8 : 14 }

        Item {
            width: parent.width
            height: Theme.controlHeight

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Arm style")
                color: Theme.textMuted
            }
            Segmented {
                id: arms
                objectName: "armStyle"
                anchors.right: parent.right
                enabled: details.skin !== null
                opacity: enabled ? 1 : 0.5
                value: details.slim
                options: [
                    { value: false, label: qsTr("Classic"), tip: qsTr("Arms 4 pixels wide") },
                    { value: true, label: qsTr("Slim"), tip: qsTr("Arms 3 pixels wide") }
                ]
                onPicked: v => {
                    details.armStylePicked(v)
                    value = Qt.binding(() => details.slim)
                }
            }
        }

        Item { width: 1; height: details.compact ? 8 : 10 }

        Item {
            width: parent.width
            height: 60

            Label {
                id: capeLabel
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Cape")
                color: Theme.textMuted
            }

            ListView {
                id: capeList
                objectName: "capePicker"
                anchors.right: parent.right
                width: Math.min(contentWidth, parent.width - capeLabel.width - 20)
                height: 60
                visible: !details.loading && Wardrobe.signedIn && details.skin !== null
                orientation: ListView.Horizontal
                spacing: 6
                clip: contentWidth > width
                boundsBehavior: Flickable.StopAtBounds
                model: details.capeChoices

                delegate: CapeSwatch {
                    required property var modelData
                    objectName: "cape-" + (modelData.capeId === "" ? "none" : modelData.capeId)
                    file: modelData.file
                    name: modelData.name
                    selected: details.capeId === modelData.capeId
                    onClicked: details.capePicked(modelData.capeId)
                }
            }
            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                visible: details.loading

                Repeater {
                    model: 3
                    Skeleton { width: 42; height: 60; radius: Theme.radius }
                }
            }
            Label {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - capeLabel.width - 20
                visible: !details.loading && !capeList.visible
                horizontalAlignment: Text.AlignRight
                text: !Wardrobe.signedIn ? qsTr("Capes belong to an account. Sign in to pick one.") : qsTr("Save this skin to pick a cape for it.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.25
            }
        }

        Item { width: 1; height: details.compact ? 10 : 14 }

        // One slot, always the same height, so the stage above never jumps.
        Item {
            id: slot
            width: parent.width
            height: 46

            Button {
                objectName: "wearButton"
                anchors.fill: parent
                visible: details.wearState === "idle" || details.wearState === "blocked"
                enabled: details.wearState === "idle"
                variant: "primary"
                size: "lg"
                iconName: "shirt"
                text: details.wearLabel
                tip: details.wearState === "blocked" ? qsTr("Another skin is on its way to Minecraft") : ""
                onClicked: details.wearRequested()
            }

            Rectangle {
                objectName: "wearProgress"
                anchors.fill: parent
                visible: details.wearState === "busy"
                radius: Theme.radius
                color: Theme.raised
                border.width: 1
                border.color: Theme.accentLine

                Accessible.role: Accessible.ProgressBar
                Accessible.name: Wardrobe.applyStage

                Label {
                    x: 14
                    y: 10
                    width: parent.width - 80
                    text: Wardrobe.applyStage
                    role: "strong"
                }
                Label {
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    y: 11
                    text: Math.round(Wardrobe.applyProgress * 100) + "%"
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
                ProgressBar {
                    x: 14
                    width: parent.width - 28
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 9
                    value: Wardrobe.applyProgress
                }
            }

            Rectangle {
                objectName: "wearDone"
                anchors.fill: parent
                visible: details.wearState === "done"
                radius: Theme.radius
                color: Theme.alpha(Theme.positive, Theme.dark ? 0.1 : 0.12)
                border.width: 1
                border.color: Theme.alpha(Theme.positive, 0.35)

                Row {
                    anchors.centerIn: parent
                    spacing: 9

                    Icon {
                        name: "check"
                        size: 18
                        color: Theme.positive
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Label {
                        text: qsTr("You are wearing this")
                        role: "title"
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }

            Rectangle {
                objectName: "wearFailed"
                anchors.fill: parent
                visible: details.wearState === "failed"
                radius: Theme.radius
                color: Theme.alpha(Theme.danger, Theme.dark ? 0.1 : 0.08)
                border.width: 1
                border.color: Theme.alpha(Theme.danger, 0.4)

                Icon {
                    id: failIcon
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    name: "circle-alert"
                    size: 16
                    color: Theme.danger
                }
                Label {
                    anchors.left: failIcon.right
                    anchors.leftMargin: 9
                    anchors.right: retry.left
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: Wardrobe.applyError
                    role: "small"
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    lineHeight: 1.15
                }
                Button {
                    id: retry
                    objectName: "wearRetry"
                    anchors.right: parent.right
                    anchors.rightMargin: 7
                    anchors.verticalCenter: parent.verticalCenter
                    variant: "primary"
                    size: "sm"
                    text: qsTr("Try again")
                    onClicked: details.wearRequested()
                }
            }

            Button {
                objectName: "wearSignIn"
                anchors.fill: parent
                visible: details.wearState === "signedOut"
                size: "lg"
                iconName: "log-in"
                text: details.skin ? qsTr("Sign in to wear this skin") : qsTr("Sign in with Microsoft")
                onClicked: details.signInRequested()
            }

            Button {
                objectName: "saveCurrentButton"
                anchors.fill: parent
                visible: details.wearState === "unsaved"
                variant: "primary"
                size: "lg"
                iconName: "plus"
                text: qsTr("Save to my wardrobe")
                onClicked: details.saveCurrentRequested()
            }

            Skeleton {
                anchors.fill: parent
                visible: details.wearState === "loading"
                radius: Theme.radius
            }
        }
    }
}
