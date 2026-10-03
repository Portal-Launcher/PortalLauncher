import QtQuick
import Portal

// What every setup step gives the flow: a heading, what the footer buttons say,
// and a body. A step that needs more than Continue adds primary() and
// secondary() functions; the flow calls them for the footer buttons and Enter.
FocusScope {
    id: step

    property var host                      // the OnboardingFlow this step belongs to
    property string title: ""
    property string lead: ""               // the one sentence under the title
    property string primaryLabel: qsTr("Continue")
    property string primaryIcon: ""
    property bool primaryEnabled: true
    property bool primaryShown: true
    property string secondaryLabel: ""
    property bool footer: true             // false when the step draws its own way forward
    property bool bare: false              // no heading or margins: the body is the whole window
    default property alias content: body.data

    readonly property bool compact: host.compact
    readonly property real column: Math.min(1000, width - 56)
    readonly property real bodyWidth: body.width
    readonly property real bodyHeight: body.height

    Item {
        id: frame
        y: step.bare ? 0 : 52 + (step.compact ? 14 : 40)
        width: step.bare ? parent.width : step.column
        height: parent.height - y - (step.bare ? 0 : step.compact ? 80 : 96)
        anchors.horizontalCenter: parent.horizontalCenter

        Label {
            id: titleLabel
            visible: step.title.length > 0
            width: parent.width
            // Anton carries a lot of air above its caps; pull the line up so the
            // caps sit on the top of the frame
            y: step.compact ? -8 : -14
            text: step.title
            role: step.compact ? "display" : "hero"
        }
        Label {
            id: leadLabel
            visible: step.lead.length > 0
            y: titleLabel.visible ? titleLabel.y + titleLabel.height + (step.compact ? 2 : 4) : 0
            width: Math.min(parent.width, 660)
            text: step.lead
            role: "title"
            font.weight: Font.Normal
            color: Theme.textMuted
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.35
        }
        Item {
            id: body
            y: !leadLabel.visible && !titleLabel.visible ? 0 : leadLabel.y + leadLabel.height + (step.compact ? 18 : 30)
            width: parent.width
            height: parent.height - y
        }
    }
}
