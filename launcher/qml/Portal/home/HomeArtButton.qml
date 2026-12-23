import QtQuick
import QtQuick.Templates as T
import Portal

// The quiet piece beside Play, as solid on a picture as on the page. Used on the hero for the
// shortcut into a world or server, and for the welcome art.
T.Button {
    id: control

    property string iconName: ""
    // A picture in place of the icon: a server's favicon or a world's icon, or
    // with `glyph` the pixel pattern for a server that has none.
    property url picture
    property string glyph: ""
    property bool pill: false
    // Short status after the label, such as "3 online".
    property string detail: ""
    property bool live: false
    property string tip: ""

    readonly property bool hasPicture: String(picture).length > 0 || glyph.length > 0
    readonly property int leadSize: hasPicture ? 22 : 16
    readonly property int sidePadding: pill ? 14 : 16
    readonly property real fixedWidth: (iconName.length > 0 || hasPicture ? leadSize + 8 : 0) + (detail.length > 0 ? detailRow.implicitWidth + 8 : 0)

    implicitHeight: pill ? 36 : 48
    readonly property int thickness: pill ? Theme.depth : Theme.depthLg
    implicitWidth: Math.ceil(label.implicitWidth + fixedWidth + sidePadding * 2)
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    topPadding: enabled ? body.travel : 0
    bottomPadding: enabled ? thickness - topPadding : 0

    Accessible.role: Accessible.Button
    Accessible.name: detail.length > 0 ? text + ", " + detail : text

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
            x: control.sidePadding
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8

            Icon {
                visible: control.iconName.length > 0 && !control.hasPicture
                name: control.iconName
                size: 16
                color: control.enabled ? Theme.text : Theme.textDisabled
                anchors.verticalCenter: parent.verticalCenter
            }
            HomeServerMark {
                visible: control.hasPicture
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
                color: control.enabled ? Theme.text : Theme.textDisabled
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
                    color: control.live && control.enabled ? Theme.textMuted : Theme.textDim
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        }
    }

    background: Item {
        Block {
            id: body
            anchors.fill: parent
            depth: control.thickness
            level: !control.enabled
            down: control.down
            face: !control.enabled ? Theme.pieceOff : control.down ? Theme.pieceDown : control.hovered ? Theme.pieceHover : Theme.piece
        }
        FocusRing {
            visible: control.visualFocus
            ringRadius: Theme.radiusPiece
        }
    }

    Tip {
        text: control.tip
        shown: (control.hovered || control.visualFocus) && !control.down
        side: "top"
    }
}
