import QtQuick
import Portal
import Portal.Backend

// The setup step around ImportPanel: the heading and the footer buttons are
// the flow's, the list and the summary are the panel's.
SetupStep {
    id: step

    title: qsTr("Import")
    lead: panel.lead
    primaryLabel: panel.primaryLabel
    primaryIcon: panel.primaryIcon
    primaryEnabled: panel.primaryEnabled
    secondaryLabel: panel.secondaryLabel
    // Sized for the launchers collapsed, so opening one grows the list into the
    // room below instead of moving the heading.
    bodyNatural: panel.collapsedHeight

    function primary() {
        panel.primary()
    }

    function secondary() {
        panel.secondary()
    }

    ImportPanel {
        id: panel
        width: parent.width
        maxHeight: Math.max(panel.collapsedHeight, step.bandBottom - step.bodyTop)
        onFinished: step.host.next()
        onCancelled: step.host.next()
    }
}
