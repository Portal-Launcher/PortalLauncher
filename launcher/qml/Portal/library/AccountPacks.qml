import QtQuick
import Portal
import Portal.Backend

// The instances of your other PCs that this one doesn't have: lists on your account, each one press away. In the
// library under the instances that are here, and in setup. Nothing is downloaded before the press.
Column {
    id: packs

    // The heading folds the list away; setup has its own heading and shows it without one.
    property bool heading: true
    // How many are shown before "Show all".
    property int most: 6
    readonly property var all: Together.otherPacks
    readonly property int count: all.length
    property bool everything: false
    // Open on a PC that has nothing yet, folded beside a library that is in use, and then as it was left.
    property bool open: !heading || Library.pref("accountPacksOpen", Library.count < 3) === true
    readonly property int brought: broughtKeys.length
    property var broughtKeys: []

    // A button in here got the keyboard: whoever scrolls brings it into view.
    signal reached(var item)

    visible: count > 0
    spacing: 0

    function fold() {
        open = !open
        Library.setPref("accountPacksOpen", open)
    }

    Item {
        id: head
        visible: packs.heading
        width: parent.width
        height: 52
        activeFocusOnTab: true

        Accessible.role: Accessible.Button
        Accessible.name: qsTr("On your account, %n instance(s)", "", packs.count)
        Accessible.description: packs.open ? qsTr("Open") : qsTr("Folded")
        Accessible.focusable: true
        Accessible.onPressAction: packs.fold()

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
                if (!event.isAutoRepeat)
                    packs.fold()
                event.accepted = true
            }
        }
        onActiveFocusChanged: if (activeFocus) packs.reached(head)

        HoverHandler {
            id: hover
            cursorShape: Qt.PointingHandCursor
        }
        TapHandler {
            onTapped: packs.fold()
        }

        Row {
            id: words
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 10
            spacing: 8

            Icon {
                name: "chevron-down"
                size: 14
                color: hover.hovered || head.activeFocus ? Theme.text : Theme.textDim
                rotation: packs.open ? 0 : -90
                anchors.verticalCenter: parent.verticalCenter

                Behavior on rotation {
                    NumberAnimation { duration: Theme.normal; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
                }
            }
            Icon {
                name: "cloud"
                size: 16
                color: Theme.textMuted
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: qsTr("On your account")
                role: "heading"
                font.pixelSize: 17
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                text: packs.count
                role: "small"
                tabular: true
                color: Theme.textDim
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Item {
            x: words.x - 8
            y: words.y - 6
            width: words.width + 16
            height: words.height + 12

            FocusRing {
                visible: head.activeFocus
                ringRadius: Theme.radiusSm
            }
        }
        Rectangle {
            anchors.left: words.right
            anchors.leftMargin: 14
            anchors.right: parent.right
            anchors.verticalCenter: words.verticalCenter
            height: 1
            color: Theme.line
        }
    }

    Label {
        visible: packs.open
        width: Math.min(parent.width, 760)
        bottomPadding: 8
        text: qsTr("Instances from your other PCs. Get one and Portal downloads the same versions here. It is the list, not your worlds: those are still on the PC you played them on.")
        role: "small"
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.3
    }

    Repeater {
        model: packs.open ? (packs.everything ? packs.all : packs.all.slice(0, packs.most)) : []

        Item {
            id: row
            required property var modelData
            readonly property int leftOut: modelData.left.length

            width: packs.width
            height: Math.max(56, facts.height + 14)

            Rectangle {
                id: plate
                anchors.verticalCenter: parent.verticalCenter
                width: 40
                height: 40
                radius: Theme.radius
                color: Theme.raised

                Icon {
                    anchors.centerIn: parent
                    visible: String(row.modelData.picture).length === 0
                    name: "package"
                    size: 18
                    color: Theme.textDim
                }
                PackIcon {
                    anchors.fill: parent
                    visible: String(row.modelData.picture).length > 0
                    source: row.modelData.picture
                }
            }
            Column {
                id: facts
                anchors.left: plate.right
                anchors.leftMargin: 12
                anchors.right: get.left
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                Label {
                    width: parent.width
                    text: row.modelData.name
                    role: "strong"
                }
                Label {
                    width: parent.width
                    role: "small"
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    text: {
                        const parts = [qsTr("Minecraft %1").arg(row.modelData.minecraft)]
                        if (row.modelData.loaderName)
                            parts.push(row.modelData.loaderName)
                        if (row.modelData.device)
                            parts.push(qsTr("from a PC with %1").arg(row.modelData.device))
                        if (row.leftOut > 0)
                            parts.push(qsTr("%n file(s) come from no site and stay there", "", row.leftOut))
                        return parts.join(", ")
                    }
                }
            }
            Button {
                id: get
                objectName: "accountPackGet-" + row.modelData.key
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                size: "sm"
                iconName: "download"
                busy: row.modelData.state === "making"
                enabled: row.modelData.state === ""
                text: row.modelData.state === "making" ? qsTr("Getting it") : row.modelData.state === "waiting" ? qsTr("Next in line") : qsTr("Get it here")
                tip: row.leftOut > 6 ? qsTr("Not carried: %1, and %n more", "", row.leftOut - 6).arg(row.modelData.left.slice(0, 6).join(", "))
                   : row.leftOut > 0 ? qsTr("Not carried: %1").arg(row.modelData.left.join(", ")) : ""
                Accessible.name: qsTr("Get %1 on this PC").arg(row.modelData.name)
                onActiveFocusChanged: if (activeFocus) packs.reached(get)
                onClicked: {
                    packs.broughtKeys = packs.broughtKeys.concat(row.modelData.key)
                    Together.bringPack(row.modelData.key)
                }
            }
        }
    }

    Button {
        id: more
        visible: packs.open && packs.count > packs.most
        variant: "ghost"
        size: "sm"
        text: packs.everything ? qsTr("Show fewer") : qsTr("Show all %1").arg(packs.count)
        onActiveFocusChanged: if (activeFocus) packs.reached(more)
        onClicked: packs.everything = !packs.everything
    }
}
