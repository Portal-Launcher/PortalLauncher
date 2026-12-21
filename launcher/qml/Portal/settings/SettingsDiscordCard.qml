import QtQuick
import Portal

// What friends see on Discord, drawn in Portal's own tones: the card on a
// profile, and under it the line the member list has room for. `card` comes
// from Settings.discord, which makes it the way the real one is made.
Item {
    id: preview

    property var card: ({})
    // The name of the Discord application, which heads the card.
    property string application: "Portal Launcher"

    readonly property bool empty: card.empty !== false
    readonly property string line1: String(card.details ?? "")
    readonly property string line2: String(card.state ?? "")
    readonly property string elapsed: String(card.elapsed ?? "")
    readonly property string picture: String(card.picture ?? "")
    readonly property string badge: String(card.badge ?? "")
    readonly property string buttonText: String(card.button ?? "")
    readonly property string buttonText2: String(card.button2 ?? "")
    readonly property string listed: String(card.listed ?? "").length > 0 ? String(card.listed) : application

    implicitWidth: 380
    implicitHeight: plate.height + (foot.visible ? foot.height + 10 : 0)

    Accessible.role: Accessible.StaticText
    Accessible.name: empty ? emptyText.text : [qsTr("Playing %1").arg(application), line1, line2, buttonText, buttonText2].filter(s => s.length > 0).join(". ")

    Rectangle {
        id: plate
        width: Math.min(parent.width, 380)
        height: preview.empty ? 76 : body.height + 28
        radius: Theme.radiusLg
        color: Theme.sunken
        border.width: 1
        border.color: Theme.line

        Label {
            id: emptyText
            visible: preview.empty
            anchors.centerIn: parent
            text: qsTr("Nothing is shown")
            role: "small"
            color: Theme.textDim
        }

        Column {
            id: body
            visible: !preview.empty
            x: 14
            y: 14
            width: parent.width - 28
            spacing: 12

            Row {
                width: parent.width
                spacing: 14

                Item {
                    id: art
                    width: 72
                    height: 72

                    // A pack's own logo, through the pictures Discover keeps.
                    Cover {
                        id: packArt
                        visible: preview.picture.length > 0 && preview.picture !== "portal"
                        anchors.fill: parent
                        radius: Theme.radius
                        source: visible ? preview.picture : ""
                        decodeSize: Qt.size(144, 144)
                    }
                    Image {
                        visible: preview.picture === "portal"
                        anchors.fill: parent
                        source: "../images/logo-128.png"
                        sourceSize: Qt.size(144, 144)
                        smooth: true
                        mipmap: true
                    }
                    // No picture to send: Discord puts something of its own here.
                    Rectangle {
                        visible: preview.picture.length === 0
                        anchors.fill: parent
                        radius: Theme.radius
                        color: Theme.raised

                        Icon {
                            anchors.centerIn: parent
                            name: "gamepad-2"
                            size: 28
                            color: Theme.textDim
                        }
                    }

                    Rectangle {
                        visible: preview.badge.length > 0
                        x: parent.width - width + 5
                        y: parent.height - height + 5
                        width: 28
                        height: 28
                        radius: 14
                        color: Theme.sunken

                        Image {
                            visible: preview.badge === "portal"
                            anchors.centerIn: parent
                            width: 22
                            height: 22
                            source: "../images/logo-128.png"
                            sourceSize: Qt.size(44, 44)
                            smooth: true
                            mipmap: true
                        }
                        Rectangle {
                            visible: preview.badge === "idle"
                            anchors.centerIn: parent
                            width: 22
                            height: 22
                            radius: 11
                            color: Theme.raised

                            Icon {
                                anchors.centerIn: parent
                                name: "moon"
                                size: 13
                                color: Theme.warning
                            }
                        }
                    }
                }

                Column {
                    width: parent.width - art.width - parent.spacing
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Label {
                        width: parent.width
                        text: preview.application
                        role: "strong"
                    }
                    Label {
                        visible: text.length > 0
                        width: parent.width
                        text: preview.line1
                        role: "small"
                    }
                    Label {
                        visible: text.length > 0
                        width: parent.width
                        text: preview.line2
                        role: "small"
                        color: Theme.textMuted
                    }
                    Row {
                        visible: preview.elapsed.length > 0
                        topPadding: 2
                        spacing: 5

                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: "gamepad-2"
                            size: 13
                            color: Theme.positive
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            text: preview.elapsed
                            role: "small"
                            tabular: true
                            color: Theme.positive
                        }
                    }
                }
            }

            // Drawings of the buttons, in Discord's order: the pack's page, then Portal's. They do nothing here.
            Repeater {
                model: [preview.buttonText, preview.buttonText2].filter(t => t.length > 0)

                Rectangle {
                    required property string modelData
                    width: body.width
                    height: 32
                    radius: Theme.radius
                    color: Theme.raised
                    border.width: 1
                    border.color: Theme.line

                    Label {
                        anchors.centerIn: parent
                        text: parent.modelData
                        role: "small"
                        font.weight: Font.Medium
                    }
                }
            }
        }
    }

    Label {
        id: foot
        visible: !preview.empty
        y: plate.height + 10
        width: parent.width
        text: qsTr("In a member list: Playing %1").arg(preview.listed)
        role: "small"
        color: Theme.textDim
    }
}
