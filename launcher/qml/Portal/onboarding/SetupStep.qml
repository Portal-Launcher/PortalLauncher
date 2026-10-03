import QtQuick
import Portal

// What every setup step gives the flow: a heading, what the footer buttons say,
// and a body. A step that needs more than Continue adds primary() and
// secondary() functions; the flow calls them for the footer buttons and Enter.
//
// The heading and body are one block, centered between the top strip and the
// footer. A step reports how tall its body wants to be in bodyNatural; the
// block is centered on that, and bodyMax says how much there is to use.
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
    // How tall the body wants to be, or -1 to take all the room there is.
    property real bodyNatural: -1
    default property alias content: body.data

    readonly property bool compact: host.compact
    readonly property real column: Math.min(1000, width - 56)
    readonly property real bodyWidth: body.width
    readonly property real bodyHeight: body.height

    // The band the block is centered in: below the top strip, above the footer.
    readonly property real bandTop: 52 + (compact ? 10 : 18)
    readonly property real bandBottom: height - (compact ? 20 : 28) - 42 - (compact ? 10 : 18)
    readonly property real headHeight: body.y
    readonly property real bodyMax: Math.max(0, bandBottom - bandTop - headHeight)
    readonly property real blockHeight: headHeight + bodyHeight
    // Where the body starts in this step, for a body that may grow past its
    // natural height and needs to know how far down it can go.
    readonly property real bodyTop: frame.y + body.y

    // Off while the step is being built, so it does not slide into place.
    property bool glide: false

    Timer {
        running: true
        interval: 700
        onTriggered: step.glide = true
    }

    Item {
        id: frame
        y: step.bare ? 0 : Math.round(step.bandTop + Math.max(0, (step.bandBottom - step.bandTop - step.blockHeight) / 2))
        width: step.bare ? parent.width : step.column
        height: step.bare ? parent.height : step.blockHeight
        anchors.horizontalCenter: parent.horizontalCenter

        // When the body changes size the block finds its new middle instead of jumping.
        Behavior on y {
            enabled: step.glide && !step.bare
            NumberAnimation { duration: Theme.slow; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.emphasized }
        }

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
            y: step.bare || (!leadLabel.visible && !titleLabel.visible) ? 0 : leadLabel.y + leadLabel.height + (step.compact ? 18 : 30)
            width: parent.width
            height: step.bare ? parent.height : step.bodyNatural < 0 ? step.bodyMax : Math.min(step.bodyNatural, step.bodyMax)
        }
    }
}
