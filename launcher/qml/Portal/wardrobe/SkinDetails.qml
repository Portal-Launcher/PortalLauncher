import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Everything about the skin on the stage: its name, arm style, cape, which
// layers show, and the button that puts it on the account.
Item {
    id: details

    property var skin: null            // a saved skin, or null while the stage shows the account's own
    property bool slim: false
    property string capeId: ""
    // idle, busy, done, failed, blocked, signedOut, loading, unsaved, none
    property string wearState: "idle"
    property bool compact: false
    property string wearLabel: qsTr("Wear this skin")
    property Item stage: null          // the SkinStage whose layers these switches turn on and off

    signal armStylePicked(bool slim)
    signal capePicked(string capeId)
    signal wearRequested()
    signal editRequested()
    signal menuRequested(Item item, real x, real y)
    signal saveCurrentRequested()
    signal signInRequested()
    signal favoriteToggled()

    readonly property bool loading: wearState === "loading"
    readonly property int pad: 16
    readonly property int labelWidth: 62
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
            const when = skin.worn > 0 ? qsTr("Worn %1").arg(Format.ago(skin.worn)) : qsTr("Added %1").arg(Format.ago(skin.added))
            return from.length > 0 ? from + "  /  " + when : when
        }
        if (wearState === "unsaved")
            return qsTr("On your account, not in your wardrobe")
        if (wearState === "signedOut")
            return qsTr("Sign in to see and change your skin")
        return qsTr("Add a skin to get started")
    }
    readonly property var capeChoices: [{ capeId: "", name: qsTr("No cape"), file: "" }].concat(Wardrobe.capes)
    readonly property bool canPickCape: !loading && Wardrobe.signedIn && skin !== null

    implicitHeight: column.implicitHeight + pad * 2

    Rectangle {
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.surface
        border.width: 1
        border.color: Theme.line
    }

    Column {
        id: column
        x: details.pad
        y: details.pad
        width: parent.width - details.pad * 2
        spacing: details.compact ? 8 : 10

        Item {
            width: parent.width
            height: 40

            Column {
                id: names
                anchors.left: parent.left
                anchors.right: actions.left
                anchors.rightMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                visible: !details.loading

                Label {
                    width: parent.width
                    text: details.heading
                    role: "title"
                }
                Label {
                    width: parent.width
                    text: details.caption
                    role: "meta"
                    color: Theme.textDim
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
                spacing: 2
                visible: details.skin !== null

                IconButton {
                    objectName: "detailsFavorite"
                    iconName: "star"
                    active: details.skin ? details.skin.favorite === true : false
                    tip: active ? qsTr("Remove from favourites") : qsTr("Add to favourites")
                    onClicked: details.favoriteToggled()
                }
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

        Rectangle {
            width: parent.width
            height: 1
            color: Theme.line
        }

        Item {
            width: parent.width
            height: Theme.controlHeight

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Arms")
                color: Theme.textMuted
            }
            Segmented {
                id: arms
                objectName: "armStyle"
                x: details.labelWidth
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

        Item {
            width: parent.width
            height: details.canPickCape ? capeList.height : Theme.controlHeight

            Label {
                y: details.canPickCape ? 18 : 8
                text: qsTr("Cape")
                color: Theme.textMuted
            }
            Row {
                id: capeList
                objectName: "capePicker"
                x: details.labelWidth
                spacing: 8
                visible: details.canPickCape

                Repeater {
                    model: details.capeChoices
                    CapeSwatch {
                        required property var modelData
                        objectName: "cape-" + (modelData.capeId === "" ? "none" : modelData.capeId)
                        file: modelData.file
                        name: modelData.name
                        selected: details.capeId === modelData.capeId
                        onClicked: details.capePicked(modelData.capeId)
                    }
                }
            }
            Label {
                x: details.labelWidth
                width: parent.width - x
                anchors.verticalCenter: parent.verticalCenter
                visible: !details.loading && !details.canPickCape
                text: !Wardrobe.signedIn ? qsTr("Sign in to pick a cape.") : qsTr("Save this skin to pick a cape for it.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
            }
        }

        // Which parts of the outer layer the stage draws. Looking only: the skin itself is not changed.
        Item {
            width: parent.width
            height: Theme.controlHeightSm
            visible: details.stage !== null && !details.compact

            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Show")
                color: Theme.textMuted
            }
            Row {
                x: details.labelWidth
                spacing: 6

                Repeater {
                    model: [
                        { key: "showHat", label: qsTr("Hat") },
                        { key: "showJacket", label: qsTr("Jacket") },
                        { key: "showSleeves", label: qsTr("Sleeves") },
                        { key: "showPants", label: qsTr("Trousers") }
                    ]

                    Chip {
                        required property var modelData
                        objectName: "show-" + modelData.key
                        quiet: true
                        text: modelData.label
                        checked: details.stage ? details.stage[modelData.key] : true
                        onClicked: {
                            details.stage[modelData.key] = !details.stage[modelData.key]
                            checked = Qt.binding(() => details.stage ? details.stage[modelData.key] : true)
                        }
                    }
                }
            }
        }

        // One slot, always the same height, so nothing under it jumps.
        Item {
            id: slot
            width: parent.width
            height: 44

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
                    y: 9
                    width: parent.width - 80
                    text: Wardrobe.applyStage
                    role: "strong"
                }
                Label {
                    anchors.right: parent.right
                    anchors.rightMargin: 14
                    y: 10
                    text: Math.round(Wardrobe.applyProgress * 100) + "%"
                    role: "small"
                    tabular: true
                    color: Theme.textMuted
                }
                ProgressBar {
                    x: 14
                    width: parent.width - 28
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 8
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

            Label {
                anchors.centerIn: parent
                visible: details.wearState === "none"
                text: qsTr("Add a skin and it shows up on the stage")
                role: "small"
                color: Theme.textDim
            }
        }
    }
}
