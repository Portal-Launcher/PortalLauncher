import QtQuick
import QtQuick.Templates as T
import Portal

// A button that sits on artwork: dark see-through plate, white ink. Used on
// the hero for the shortcut into a world or server, and for the welcome art.
T.Button {
    id: control

    property string iconName: ""
    // A picture in place of the icon: a server's favicon or a world's icon, or
    // with `glyph` the pixel pattern for a server that has none.
    property url picture
    property string glyph: ""
    // Wide and larger, for a place somebody knows by its looks.
    property url view
    property bool pill: false
    // Short status after the label, such as "3 online".
    property string detail: ""
    property bool live: false
    property string tip: ""

    readonly property bool hasPicture: String(picture).length > 0 || glyph.length > 0
    readonly property bool viewed: String(view).length > 0
    readonly property int leadSize: viewed ? 68 : hasPicture ? 22 : 16
    readonly property int sidePadding: pill ? 14 : 16
    readonly property real fixedWidth: (viewed ? leadSize + 12 - sidePadding + 5 : iconName.length > 0 || hasPicture ? leadSize + 8 : 0) + (detail.length > 0 ? detailRow.implicitWidth + 8 : 0)

    implicitHeight: pill ? 36 : 48
    implicitWidth: Math.ceil(label.implicitWidth + fixedWidth + sidePadding * 2)
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    scale: down ? Theme.pressScale : 1
    opacity: enabled ? 1 : 0.5

    Accessible.role: Accessible.Button
    Accessible.name: detail.length > 0 ? text + ", " + detail : text

    Behavior on scale {
        NumberAnimation { duration: Theme.instant; easing.type: Easing.OutCubic }
    }

    Accessible.onPressAction: clicked()

    Keys.onReturnPressed: event => {
        if (!event.isAutoRepeat)
            clicked()
    }
    Keys.onEnterPressed: event => {
        if (!event.isAutoRepeat)
            clicked()
    }

    contentItem: Item {
        Row {
            x: control.viewed ? 5 : control.sidePadding
            anchors.verticalCenter: parent.verticalCenter
            spacing: control.viewed ? 12 : 8

            Loader {
                visible: active
                active: control.viewed
                width: control.leadSize
                height: 38
                sourceComponent: Cover {
                    source: control.view
                    radius: Theme.radius - 4
                    decodeSize: Qt.size(256, 144)
                    placeholder: "transparent"
                }
            }
            Icon {
                visible: control.iconName.length > 0 && !control.hasPicture && !control.viewed
                name: control.iconName
                size: 16
                color: Theme.onArt
                anchors.verticalCenter: parent.verticalCenter
            }
            HomeServerMark {
                visible: control.hasPicture && !control.viewed
                width: control.leadSize
                height: control.leadSize
                radius: 6
                icon: control.picture
                address: control.glyph
                decodeSize: Qt.size(64, 64)
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                id: label
                width: Math.min(implicitWidth, Math.max(24, control.width - control.fixedWidth - control.sidePadding * 2))
                text: control.text
                role: "strong"
                font.weight: control.pill ? Font.Medium : Font.DemiBold
                color: Theme.onArt
                anchors.verticalCenter: parent.verticalCenter
            }
            Row {
                id: detailRow
                visible: control.detail.length > 0
                spacing: 6
                leftPadding: 2
                anchors.verticalCenter: parent.verticalCenter

                Label {
                    text: control.detail
                    role: "small"
                    tabular: true
                    color: control.live ? Theme.onArtMuted : Theme.onArtDim
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }

    background: Rectangle {
        radius: control.pill ? height / 2 : Theme.radius
        color: control.down ? Theme.artPlateDown : control.hovered ? Theme.artPlateHover : Theme.artPlate
        border.width: 1
        border.color: control.hovered || control.visualFocus ? Theme.onArtLineStrong : Theme.onArtLine

        Behavior on color {
            ColorAnimation { duration: Theme.fast }
        }
        Behavior on border.color {
            ColorAnimation { duration: Theme.fast }
        }

        FocusRing {
            visible: control.visualFocus
            ringRadius: parent.radius
        }
    }

    Tip {
        text: control.tip
        shown: (control.hovered || control.visualFocus) && !control.down
        side: "top"
    }
}
