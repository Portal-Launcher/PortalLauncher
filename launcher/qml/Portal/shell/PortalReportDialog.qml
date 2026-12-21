import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format

// One of Portal's own crash reports, or Portal's log of this session: what it says in plain words,
// and the text exactly as it would be passed on, with the ways to pass it on.
//
// The text is prepared when the dialog opens: tokens, account names, this PC's user name, email and
// network addresses are already out of it. Copy and Share hand on that same text and nothing else,
// so what is on screen here is what goes. Nothing is sent until Share is pressed.
Dialog {
    id: dialog
    objectName: "portalReport"

    // "log", or the id of a report (Diagnostics.crashes[n].id).
    property string what: "log"
    // The report's entry from Diagnostics, empty for the log.
    property var report: ({})
    readonly property bool isCrash: what !== "log"

    property string text: ""
    property int lines: 0
    property string error: ""
    property bool preparing: false
    property string link: ""
    property string shareError: ""
    readonly property bool sharing: Diagnostics.sharing

    // The start of it is shown; a long log would take a while to lay out and nobody reads it here.
    readonly property int shownLines: 140
    readonly property string shown: {
        if (text.length === 0)
            return ""
        let at = -1
        for (let n = 0; n < shownLines; n++) {
            at = text.indexOf("\n", at + 1)
            if (at < 0)
                return text
        }
        return text.slice(0, at)
    }

    function openFor(newWhat, entry) {
        what = newWhat
        report = entry || ({})
        text = ""
        lines = 0
        error = ""
        link = ""
        shareError = ""
        preparing = true
        open()
        Diagnostics.prepare(newWhat)
    }

    readonly property string iconName: {
        switch (report.kind) {
        case "driver": return "monitor"
        case "overlay": return "layers"
        case "memory": return "memory-stick"
        case "outside": return "puzzle"
        default: return "bug"
        }
    }
    readonly property string whenLine: {
        if (!isCrash || !report.when)
            return ""
        const at = new Date(report.when)
        const day = Format.ago(report.when)
        const time = at.toLocaleTimeString(Qt.locale(), Locale.ShortFormat)
        const ran = report.uptime >= 0 ? (report.uptime < 90 ? qsTr("while it was starting") : qsTr("after %1 running").arg(dialog.duration(report.uptime))) : ""
        return [qsTr("%1, at %2").arg(day).arg(time), ran].filter(t => t.length > 0).join(", ")
    }
    function duration(seconds) {
        const minutes = Math.round(seconds / 60)
        if (minutes < 60)
            return Format.count(minutes, qsTr("1 minute"), qsTr("%1 minutes"))
        const hours = Math.round(minutes / 60)
        return Format.count(hours, qsTr("1 hour"), qsTr("%1 hours"))
    }

    width: Math.min(620, parent.width - 48)
    title: isCrash ? qsTr("Portal closed unexpectedly") : qsTr("Portal's log")
    subtitle: isCrash ? whenLine : qsTr("Everything Portal noted since it started. Helpful to whoever is helping you.")

    Connections {
        target: Diagnostics
        function onPrepared(what, text, lines, error) {
            if (what !== dialog.what)
                return
            dialog.preparing = false
            dialog.text = text
            dialog.lines = lines
            dialog.error = error
        }
        function onShared(what, link, error) {
            if (what !== dialog.what)
                return
            dialog.link = link
            dialog.shareError = error
            if (link.length > 0)
                App.toast("success", qsTr("Link copied"), qsTr("Paste it wherever you are asking for help."))
        }
        function onCopied(what) {
            if (what === dialog.what)
                App.toast("success", isCrash ? qsTr("Report copied") : qsTr("Log copied"), qsTr("With your names and sign-in taken out."))
        }
    }

    // What happened and what to do, in the words of the reading.
    Rectangle {
        visible: dialog.isCrash
        width: parent.width
        height: reading.height + 28
        radius: Theme.radius
        color: Theme.raised
        border.width: 1
        border.color: Theme.line

        Rectangle {
            id: mark
            x: 14
            y: 14
            width: 36
            height: 36
            radius: Theme.radius
            color: Qt.rgba(Theme.danger.r, Theme.danger.g, Theme.danger.b, 0.12)

            Icon {
                anchors.centerIn: parent
                name: dialog.iconName
                size: 18
                color: Theme.danger
            }
        }
        Column {
            id: reading
            x: mark.x + mark.width + 14
            y: 14
            width: parent.width - x - 16
            spacing: 4

            Label {
                width: parent.width
                text: dialog.report.cause || ""
                role: "strong"
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
            Label {
                width: parent.width
                text: dialog.report.advice || ""
                color: Theme.textMuted
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                lineHeight: 1.3
            }
            Label {
                visible: dialog.report.sameVersion === false
                width: parent.width
                text: qsTr("That was version %1; this is %2, which may already have a fix.").arg(dialog.report.version || "").arg(App.version)
                role: "small"
                color: Theme.textDim
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
            }
        }
    }

    // The text itself, as it would leave.
    Label {
        width: parent.width
        text: dialog.preparing ? qsTr("Preparing, and taking out what names you…")
            : dialog.error.length > 0 ? dialog.error
            : dialog.lines > dialog.shownLines ? qsTr("What is shared: %1. The first %2 are shown here.").arg(Format.count(dialog.lines, qsTr("1 line"), qsTr("%1 lines"))).arg(dialog.shownLines)
            : qsTr("What is shared: %1, all shown here.").arg(Format.count(dialog.lines, qsTr("1 line"), qsTr("%1 lines")))
        role: "small"
        color: dialog.error.length > 0 ? Theme.danger : Theme.textDim
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
    }

    Rectangle {
        width: parent.width
        height: 220
        radius: Theme.radius
        color: Theme.sunken
        border.width: 1
        border.color: Theme.line
        clip: true

        // Lines of the shape of a log while it is prepared, so the box does not flash from empty to full.
        Column {
            visible: dialog.preparing
            x: 12
            y: 14
            spacing: 9

            Repeater {
                model: [0.62, 0.48, 0.71, 0.4, 0.66, 0.55, 0.3, 0.6]
                delegate: Skeleton {
                    required property real modelData
                    width: (dialog.width - 74) * modelData
                    height: 8
                }
            }
        }

        Flickable {
            id: textFlick
            objectName: "portalReportScroll"
            visible: !dialog.preparing && dialog.text.length > 0
            anchors.fill: parent
            anchors.margins: 1
            contentWidth: width
            contentHeight: shownText.implicitHeight + 20
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            ScrollBar.vertical: ScrollBar {}
            SmoothWheel {
                flickable: textFlick
            }

            TextEdit {
                id: shownText
                objectName: "portalReportText"
                x: 12
                y: 10
                width: textFlick.width - 24
                // Long paths and stack lines wrap instead of running off the edge.
                wrapMode: TextEdit.WrapAtWordBoundaryOrAnywhere
                text: dialog.shown
                readOnly: true
                selectByMouse: true
                color: Theme.textMuted
                selectionColor: Theme.accent
                font.family: Theme.fontMono
                font.pixelSize: 11
                textFormat: TextEdit.PlainText
                Accessible.name: dialog.isCrash ? qsTr("The report") : qsTr("The log")
            }
        }
    }

    // Before anything leaves: what was taken out, and who can read a link.
    Row {
        width: parent.width
        spacing: 8

        Icon {
            id: shield
            name: "shield-check"
            size: 14
            color: Theme.positive
            y: 1
        }
        Label {
            width: parent.width - shield.width - 8
            text: qsTr("Sign-in tokens, your account names, this PC's user name, email and network addresses are taken out. Share uploads it to %1, where anyone with the link can read it.").arg(Diagnostics.shareHost)
            role: "small"
            color: Theme.textDim
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            lineHeight: 1.3
        }
    }

    // A link made, or why there is none.
    Label {
        visible: dialog.link.length > 0 || dialog.shareError.length > 0
        width: parent.width
        objectName: "portalReportLink"
        text: dialog.link.length > 0 ? qsTr("Link on your clipboard: %1").arg(dialog.link) : qsTr("Not shared: %1").arg(dialog.shareError)
        role: "small"
        color: dialog.link.length > 0 ? Theme.positive : Theme.danger
        wrapMode: Text.WrapAnywhere
        elide: Text.ElideNone
    }

    actions: [
        Button {
            objectName: "portalReportFiles"
            variant: "ghost"
            iconName: "folder-open"
            text: qsTr("Show files")
            tip: dialog.isCrash ? qsTr("The report, the log of that session and a dump for developers. The dump stays on this PC.") : qsTr("All of Portal's logs")
            onClicked: Diagnostics.open(dialog.isCrash ? "crashes" : "logs")
        },
        Button {
            objectName: "portalReportCopy"
            iconName: "copy"
            text: qsTr("Copy")
            enabled: dialog.text.length > 0
            onClicked: Diagnostics.copy(dialog.what)
        },
        // Once there is a link to paste, the place most people ask is one press away.
        Button {
            objectName: "portalReportDiscord"
            visible: dialog.link.length > 0 && App.discordUrl.length > 0
            variant: "ghost"
            iconName: "message-circle"
            text: qsTr("Ask on Discord")
            tip: qsTr("Opens Portal's Discord. Paste the link with your question.")
            onClicked: App.openExternal(App.discordUrl)
        },
        Button {
            objectName: "portalReportShare"
            variant: "primary"
            iconName: dialog.link.length > 0 ? "check" : "link"
            text: dialog.link.length > 0 ? qsTr("Shared") : dialog.shareError.length > 0 ? qsTr("Try again") : qsTr("Share link")
            tip: qsTr("Upload to %1 and copy the link").arg(Diagnostics.shareHost)
            busy: dialog.sharing
            enabled: dialog.text.length > 0 && !dialog.sharing && dialog.link.length === 0
            onClicked: {
                dialog.shareError = ""
                Diagnostics.share(dialog.what)
            }
        }
    ]
}
