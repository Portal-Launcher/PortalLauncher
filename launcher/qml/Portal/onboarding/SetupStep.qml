import QtQuick
import Portal

// What every setup step gives the flow: a heading, what the footer buttons say,
// and a body. A step that needs more than Continue adds primary() and
// secondary() functions; the flow calls them for the footer buttons and Enter.
//
// The heading and body are one block. Its title stands on the same line in every
// step, so going on changes the words and not where to look; a block too tall for
// that moves up as far as it has to. A step reports how tall its body wants to be in
// bodyNatural, and bodyMax says how much there is to use. When
// the block is taller than the room the whole step scrolls, and focus moving
// to a control that is out of view scrolls it in.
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
    property bool question: false          // asks something with nothing chosen beforehand (see SetupFlow.settle)
    property bool bare: false              // no heading or margins: the body is the whole window
    // How tall the body wants to be, or -1 to take all the room there is.
    property real bodyNatural: -1
    default property alias content: body.data

    readonly property bool compact: host.compact
    readonly property real column: Math.min(1000, width - 56)
    readonly property real bodyWidth: body.width
    readonly property real bodyHeight: body.height

    // The strip between the top bar and the footer, and the band inside it
    // that the block is centered in.
    readonly property real stripTop: 52
    readonly property real stripBottom: height - (compact ? 20 : 28) - 42
    readonly property real edge: compact ? 10 : 18
    readonly property real bandTop: stripTop + edge
    readonly property real bandBottom: stripBottom - edge
    readonly property real headHeight: body.y
    readonly property real bodyMax: Math.max(0, bandBottom - bandTop - headHeight)
    readonly property real blockHeight: headHeight + bodyHeight
    readonly property bool scrolls: !bare && blockHeight > bandBottom - bandTop
    // Where the block starts in the scrolling strip, and in this step.
    // Higher in a small window, where the tallest step has no more room than that above it.
    readonly property real titleLine: (bandBottom - bandTop) * (bandBottom - bandTop < 640 ? 0.05 : 0.12)
    readonly property real blockTop: Math.round(edge + Math.max(0, Math.min(title.length > 0 ? titleLine : Infinity, (bandBottom - bandTop - blockHeight) / 2)))
    // Where the body starts in this step, for a body that may grow past its
    // natural height and needs to know how far down it can go.
    readonly property real bodyTop: stripTop + blockTop + body.y

    // Off while the step is being built, so it does not slide into place.
    property bool glide: false

    Timer {
        running: true
        interval: 700
        onTriggered: step.glide = true
    }

    Flickable {
        id: scroller
        y: step.bare ? 0 : step.stripTop
        width: parent.width
        height: step.bare ? step.height : Math.max(0, step.stripBottom - step.stripTop)
        contentWidth: width
        contentHeight: step.bare ? height : Math.max(height, 2 * step.edge + step.blockHeight)
        interactive: step.scrolls
        clip: step.scrolls
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar {}

        SmoothWheel {
            flickable: scroller
        }

        Item {
            id: frame
            y: step.bare ? 0 : step.blockTop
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
                // Not so wide that its end reaches the bright side of the picture.
                width: Math.min(parent.width, 540)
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
                height: step.bare ? parent.height : step.bodyNatural < 0 ? step.bodyMax : step.bodyNatural
            }
        }
    }

    FocusScroll {
        view: scroller
    }
}
