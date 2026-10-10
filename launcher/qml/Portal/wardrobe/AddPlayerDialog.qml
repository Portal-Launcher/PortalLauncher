import QtQuick
import Portal
import Portal.Backend

// Fetches the skin a player wears right now and saves a copy of it.
Dialog {
    id: dialog

    readonly property string phase: Wardrobe.lookup.state   // idle, searching, found, missing, failed
    readonly property string wanted: field.text.trim()
    readonly property bool validName: /^[A-Za-z0-9_]{3,16}$/.test(wanted)

    title: qsTr("Add a player's skin")
    subtitle: qsTr("Type a Minecraft name to fetch the skin that player is wearing right now.")

    onAboutToShow: {
        field.clear()
        Wardrobe.clearLookup()
    }
    onOpened: field.forceActiveFocus()
    onClosed: Wardrobe.clearLookup()

    // Opens with a name already typed and looks it up.
    function lookFor(name) {
        open()
        field.text = name
        find()
    }

    function find() {
        if (validName && phase !== "searching")
            Wardrobe.lookupPlayer(wanted)
    }

    function confirm() {
        if (phase === "found") {
            Wardrobe.addFromLookup()
            close()
        } else {
            find()
        }
    }

    actions: [
        Button {
            text: qsTr("Cancel")
            onClicked: dialog.close()
        },
        Button {
            objectName: "playerDialogConfirm"
            variant: "primary"
            enabled: dialog.phase === "found" || dialog.validName
            busy: dialog.phase === "searching"
            iconName: dialog.phase === "found" ? "plus" : "search"
            text: dialog.phase === "found" ? qsTr("Add to wardrobe") : qsTr("Find player")
            onClicked: dialog.confirm()
        }
    ]

    TextField {
        id: field
        objectName: "playerDialogField"
        width: parent.width
        iconName: "user-search"
        placeholderText: qsTr("Player name")
        maximumLength: 16
        invalid: dialog.wanted.length > 0 && !dialog.validName && !activeFocus
        onTextEdited: {
            if (dialog.phase !== "idle")
                Wardrobe.clearLookup()
        }
        onAccepted: dialog.confirm()
    }

    Rectangle {
        width: parent.width
        height: 136
        radius: Theme.radiusLg
        color: Theme.sunken
        border.width: 1
        border.color: Theme.line

        // Nothing looked up yet
        Label {
            anchors.centerIn: parent
            width: parent.width - 48
            visible: dialog.phase === "idle"
            horizontalAlignment: Text.AlignHCenter
            text: dialog.wanted.length > 0 && !dialog.validName ? qsTr("Minecraft names are 3 to 16 letters, digits or underscores.")
                                                                 : qsTr("The skin shows up here before anything is saved.")
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }

        Row {
            anchors.centerIn: parent
            visible: dialog.phase === "searching"
            spacing: 10

            Spinner {
                size: 16
                running: dialog.phase === "searching"
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: qsTr("Looking for %1").arg(Wardrobe.lookup.name)
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Item {
            anchors.fill: parent
            visible: dialog.phase === "found"

            StillFigure {
                id: preview
                x: 14
                y: 8
                width: 86
                height: Math.round(parent.height - 14)
                file: dialog.phase === "found" ? Wardrobe.lookup.file : ""
                slim: Wardrobe.lookup.slim
            }
            Column {
                anchors.left: preview.right
                anchors.leftMargin: 14
                anchors.right: parent.right
                anchors.rightMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                spacing: 5

                Label {
                    width: parent.width
                    text: Wardrobe.lookup.name
                    role: "title"
                }
                Label {
                    width: parent.width
                    text: Wardrobe.lookup.slim ? qsTr("Slim arms") : qsTr("Classic arms")
                    role: "meta"
                    color: Theme.textDim
                }
                Label {
                    width: parent.width
                    topPadding: 4
                    text: qsTr("You get a copy. It stays the same if they change theirs later.")
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    lineHeight: 1.25
                }
            }
        }

        Column {
            anchors.centerIn: parent
            width: parent.width - 48
            visible: dialog.phase === "missing" || dialog.phase === "failed"
            spacing: 6

            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                name: dialog.phase === "missing" ? "user-x" : "wifi-off"
                size: 20
                color: dialog.phase === "missing" ? Theme.warning : Theme.danger
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: dialog.phase === "missing" ? qsTr("No player is called %1").arg(Wardrobe.lookup.name) : qsTr("Minecraft did not answer")
                role: "strong"
            }
            Label {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                // The backend may know better than the general advice (a skin that could not be used, say).
                text: Wardrobe.lookup.message ? Wardrobe.lookup.message
                                              : dialog.phase === "missing" ? qsTr("Check the spelling. Capital letters do not matter.")
                                                                           : qsTr("Check your connection, then press Find player again.")
                role: "small"
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }
    }
}
