import QtQuick
import Portal
import Portal.Backend

// One version's notes, as the release has them: a line about all of it, then what was added, changed and fixed. A line
// about a page of Portal has a button that goes there.
Column {
    id: notes

    // {version, date, intro, sections}: PortalUpdate.news, nextNews and history.
    property var release: ({})
    // The pages a line may lead to. Not before the version that has them is in.
    property bool leads: true

    signal navigate(string page, var args)

    readonly property var known: ["home", "library", "discover", "friends", "stats", "wardrobe", "settings"]
    function target(go) {
        if (!notes.leads || !go)
            return null
        const parts = go.split("/")
        if (known.indexOf(parts[0]) < 0 || (parts[0] !== "home" && App.pages.indexOf(parts[0]) < 0))
            return null
        return { page: parts[0], args: parts.length > 1 && parts[0] === "settings" ? { section: parts[1] } : {} }
    }
    function safe(text) {
        return String(text).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
    }

    spacing: 14

    Label {
        visible: text.length > 0
        width: parent.width
        text: notes.release.intro || ""
        textFormat: Text.PlainText
        color: Theme.textMuted
        wrapMode: Text.WordWrap
        elide: Text.ElideNone
        lineHeight: 1.3
    }

    Repeater {
        model: notes.release.sections || []

        Column {
            id: section
            required property var modelData

            width: notes.width
            spacing: 7

            Label {
                visible: text.length > 0
                width: parent.width
                bottomPadding: 1
                text: section.modelData.title
                role: "strong"
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Repeater {
                model: section.modelData.lines

                Item {
                    id: entry
                    required property var modelData
                    readonly property var to: notes.target(modelData.go)

                    width: section.width
                    height: Math.max(line.height, show.visible ? show.height : 0)

                    Label {
                        visible: entry.modelData.item
                        x: 2
                        text: "\u2022"
                        color: Theme.textDim
                        lineHeight: 1.3
                        Accessible.ignored: true
                    }
                    Label {
                        id: line
                        x: entry.modelData.item ? 16 : 0
                        width: parent.width - x - (show.visible ? show.width + 12 : 0)
                        textFormat: Text.StyledText
                        text: (entry.modelData.lead ? "<b><font color=\"" + Theme.text + "\">" + notes.safe(entry.modelData.lead) + "</font></b> " : "") + notes.safe(entry.modelData.text)
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        lineHeight: 1.3
                    }
                    Button {
                        id: show
                        visible: entry.to !== null
                        anchors.right: parent.right
                        size: "sm"
                        variant: "ghost"
                        text: qsTr("Show me")
                        Accessible.name: qsTr("Show me: %1").arg(entry.modelData.lead || entry.modelData.text)
                        onClicked: notes.navigate(entry.to.page, entry.to.args)
                    }
                }
            }
        }
    }
}
