import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// Everything about the skin on the stage: its name, arm style, cape, which
// layers show, and the button that puts it on the account. It stands on the page
// itself: the stage beside it is the one framed thing.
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
    // Nothing on the stage that arms, a cape or layers could apply to.
    readonly property bool bare: skin === null && !loading && wearState !== "unsaved"
    readonly property int labelWidth: Math.max(62, Math.ceil(Math.max(armsLabel.implicitWidth, capeLabel.implicitWidth, showLabel.implicitWidth)) + 14)
    readonly property string heading: {
        if (skin)
            return skin.name
        if (wearState === "unsaved")
            return qsTr("Your current skin")
        if (wearState === "signedOut")
            return qsTr("No account signed in")
        return qsTr("No skin selected")
    }
    readonly property string caption: {
        if (skin) {
            const from = ({
                "account": qsTr("From your account"),
                "file": qsTr("From a file"),
                "player": qsTr("From a player"),
                "url": qsTr("From a link"),
                "editor": qsTr("Made in the editor"),
                "copy": qsTr("A copy"),
                "history": qsTr("From your skin history")
            })[skin.origin] || ""
            const when = Format.agoInside(skin.worn > 0 ? skin.worn : skin.added)
            if (from.length === 0)
                return (skin.worn > 0 ? qsTr("Worn %1") : qsTr("Added %1")).arg(when)
            //: %1 is where a skin came from, %2 how long ago: "From your account, worn 3 days ago"
            return (skin.worn > 0 ? qsTr("%1, worn %2") : qsTr("%1, added %2")).arg(from).arg(when)
        }
        if (wearState === "unsaved")
            return qsTr("On your account, not in your wardrobe")
        if (wearState === "signedOut")
            return qsTr("Sign in to wear skins and capes")
        // The list beside the stage already says how one comes in.
        return ""
    }
    readonly property bool canPickCape: !loading && Wardrobe.signedIn && skin !== null && Wardrobe.capes.length > 0
    readonly property alias capes: capeList

    implicitHeight: column.implicitHeight

    Column {
        id: column
        width: parent.width
        spacing: details.compact ? 8 : 12

        // The name is the loudest thing beside the stage, in the display face. What it is and
        // when it was worn sits under it across the whole width, so it never has to be cut.
        Item {
            width: parent.width
            height: details.compact ? 32 : 48

            Label {
                id: nameLabel
                objectName: "detailsName"
                anchors.left: parent.left
                anchors.right: actions.visible ? actions.left : parent.right
                anchors.rightMargin: actions.visible ? 10 : 0
                anchors.verticalCenter: parent.verticalCenter
                visible: !details.loading
                text: details.heading
                // The display face is for a skin's name. With no skin this says a state, so it is
                // set as one, quieter.
                readonly property bool named: details.skin !== null || details.wearState === "unsaved"
                role: named ? "display" : "title"
                color: named ? Theme.text : Theme.textMuted
                font.pixelSize: named ? (details.compact ? 24 : 40) : 15
                // A long name steps down a size before it is cut.
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 18
            }
            Skeleton {
                anchors.verticalCenter: parent.verticalCenter
                width: 150
                height: 18
                visible: details.loading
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
                    tip: active ? qsTr("Remove from favorites") : qsTr("Add to favorites")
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

        Label {
            objectName: "detailsCaption"
            width: parent.width
            visible: !details.loading && text.length > 0
            topPadding: -4
            text: details.caption
            // Where a skin came from and when is metadata; the other states are sentences.
            role: details.skin ? "meta" : "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }
        Skeleton {
            visible: details.loading
            width: 210
            height: 10
        }

        // Air between what it is and what can be changed about it.
        Item {
            width: 1
            height: 4
            visible: !details.bare && !details.compact
        }

        Item {
            width: parent.width
            visible: !details.bare
            height: Theme.controlHeight

            Label {
                id: armsLabel
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Arms")
                color: Theme.textMuted
            }
            Segmented {
                id: arms
                objectName: "armStyle"
                x: details.labelWidth
                visible: details.skin !== null || details.loading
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
            // What a skin that is not saved has is said, not offered.
            Label {
                x: details.labelWidth
                width: parent.width - x
                anchors.verticalCenter: parent.verticalCenter
                visible: !arms.visible
                text: details.slim ? qsTr("Slim") : qsTr("Classic")
            }
        }

        Item {
            width: parent.width
            visible: !details.bare
            height: details.canPickCape ? capeList.height : Theme.controlHeight

            Label {
                id: capeLabel
                y: details.canPickCape ? 18 : 8
                text: qsTr("Cape")
                color: Theme.textMuted
            }
            CapePicker {
                id: capeList
                x: details.labelWidth
                width: parent.width - x
                visible: details.canPickCape
                capes: Wardrobe.capes
                capeId: details.capeId
                onPicked: capeId => details.capePicked(capeId)
            }
            Label {
                x: details.labelWidth
                width: parent.width - x
                anchors.verticalCenter: parent.verticalCenter
                visible: !details.loading && Wardrobe.signedIn && details.skin !== null && Wardrobe.capes.length === 0
                text: qsTr("This account has no capes.")
                role: "small"
                color: Theme.textDim
            }
            Label {
                x: details.labelWidth
                width: parent.width - x
                anchors.verticalCenter: parent.verticalCenter
                // An account with no capes has its own line above, so this one keeps quiet for it.
                visible: !details.loading && (!Wardrobe.signedIn || details.skin === null)
                text: !Wardrobe.signedIn ? qsTr("Sign in to pick a cape.") : qsTr("Save this skin to pick its arms and a cape.")
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
            }
        }

        // Which parts of the outer layer the stage draws. Looking only: the skin itself is not changed.
        Item {
            width: parent.width
            height: Theme.controlHeightSm
            visible: details.stage !== null && !details.compact && !details.bare

            Label {
                id: showLabel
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

        Item {
            width: 1
            height: 2
            visible: slot.visible && !details.compact
        }

        // One slot, always the same height, so nothing under it jumps.
        Item {
            id: slot
            width: parent.width
            // Bare and signed in, the ways to bring a skin in are right under this panel.
            visible: details.wearState !== "none"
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
                tip: details.wearState === "blocked" ? qsTr("Another skin change has to finish first") : ""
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

        }
    }
}
