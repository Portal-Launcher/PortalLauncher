import QtQuick
import Portal
import Portal.Backend
import "../Format.js" as Format
import "InstanceWords.js" as InstanceWords

// One file's newer version, as the updates backend has it: from what to what,
// how new and how big, what its author says changed, what it would bring in or
// leave behind, what makes it risky, and the choices about it (take it, hold the
// file where it is with a reason, skip just this version). Also what was chosen
// before: a hold says why, a skip says which version, and both can be undone.
//
// Its buttons say padArrows: a controller's Up and Down are tried on them as keys first, so
// under a row of the content list they walk that row's details (see walk in
// InstanceContentDetail). Anywhere else nothing takes them and they move from control to
// control as usual.
Column {
    id: offerView

    function walk(event) {
        for (let p = offerView.parent; p; p = p.parent) {
            if (p.rowDetails === true) {
                p.walk(event)
                return
            }
        }
        event.accepted = false
    }

    property var item: null
    property var content: null
    property color tint: Theme.accentText
    // In the review dialog the changelog has the room to be read in full.
    property bool roomy: false
    // Choices made here are said and undone by whoever shows it; the dialog keeps its own list.
    property bool showActions: true

    signal updateRequested()
    signal jumpRequested(string fileId)

    readonly property string instanceId: content && content.instance ? content.instance.instanceId : ""
    readonly property string key: item && content ? content.updateKey(item) : ""
    readonly property var offer: {
        const r = Updates.revision
        return key.length > 0 && instanceId.length > 0 ? Updates.offer(instanceId, key) : ({})
    }
    readonly property bool known: offer.key !== undefined
    readonly property var notes: {
        const r = Updates.revision
        return known && visible ? Updates.changelog(instanceId, key) : ({ state: "" })
    }
    // The mod the hold form was opened for. This view goes from mod to mod, and the form is never
    // another one's; coming back to its own finds it as it was left.
    property string holdKey: ""
    readonly property bool holding: holdKey.length > 0 && holdKey === key
    // The mod the words in the form are about.
    property string reasonKey: ""
    property bool fullNotes: false

    visible: known
    spacing: 10

    function sizeText(bytes) {
        if (!bytes || bytes <= 0)
            return ""
        if (bytes < 1024 * 1024)
            return qsTr("%1 KB").arg(Math.max(1, Math.round(bytes / 1024)))
        return qsTr("%1 MB").arg((bytes / 1024 / 1024).toFixed(bytes < 10 * 1024 * 1024 ? 1 : 0))
    }

    Rectangle {
        width: parent.width
        height: body.height + 24
        radius: Theme.radius
        color: offerView.offer.counted ? Theme.alpha(offerView.tint, Theme.dark ? 0.1 : 0.08) : Theme.raised
        border.width: offerView.offer.counted ? 0 : 1
        border.color: Theme.line

        Column {
            id: body
            x: 12
            y: 12
            width: parent.width - 24
            spacing: 10

            // From what to what, and the facts that decide whether to take it. The two versions sit
            // beside what this is when they fit, and go to a line of their own when they do not.
            Item {
                width: parent.width
                height: Math.max(28, head.height)

                Flow {
                    id: head
                    width: parent.width - (take.visible ? take.width + 10 : 0)
                    spacing: 8

                    Row {
                        id: status
                        width: Math.min(implicitWidth, head.width)
                        height: 28
                        spacing: 8

                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: offerView.offer.held ? "pin" : offerView.offer.crashSkipped ? "triangle-alert" : offerView.offer.skipped ? "skip-forward" : offerView.offer.packSet ? "package" : "arrow-up"
                            size: 14
                            color: offerView.offer.counted ? offerView.tint : Theme.textMuted
                        }
                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, head.width - 22)
                            role: "strong"
                            text: offerView.offer.held ? qsTr("Held at %1").arg(offerView.offer.heldVersion || offerView.offer.from)
                                : offerView.offer.crashSkipped ? qsTr("%1 is left out").arg(offerView.offer.to)
                                : offerView.offer.skipped ? qsTr("You skipped %1").arg(offerView.offer.to)
                                : offerView.offer.packSet ? qsTr("The pack sets this version")
                                : qsTr("Update available")
                        }
                    }
                    // A held file says what it is held at in the words before; here only what is out.
                    VersionPair {
                        objectName: "offerVersions"
                        height: 28
                        room: head.width
                        from: offerView.offer.held ? "" : offerView.offer.from || ""
                        to: offerView.offer.held ? qsTr("%1 is out").arg(offerView.offer.to || "") : offerView.offer.to || ""
                        fromFull: offerView.offer.held ? "" : offerView.offer.fromFull || ""
                        toFull: offerView.offer.toFull || ""
                        toColor: offerView.offer.counted ? offerView.tint : Theme.text
                    }
                }
                Button {
                    id: take
                    objectName: "offerUpdate"
                    property bool padArrows: true
                    Keys.onUpPressed: event => offerView.walk(event)
                    Keys.onDownPressed: event => offerView.walk(event)
                    visible: offerView.showActions && !offerView.offer.held
                    anchors.right: parent.right
                    y: 0
                    size: "sm"
                    variant: offerView.offer.counted ? "primary" : "secondary"
                    iconName: "arrow-up"
                    busy: offerView.item !== null && offerView.item.updating
                    enabled: offerView.item !== null && !offerView.item.updating && !offerView.offer.held
                    text: offerView.offer.packSet || offerView.offer.skipped ? qsTr("Update anyway") : qsTr("Update")
                    tip: offerView.offer.held ? qsTr("Held: let go of it first") : ""
                    onClicked: offerView.offer.counted ? offerView.updateRequested() : offerView.content.updateNow(offerView.item)
                }
            }

            // Channel, age and size: the three things people weigh first.
            Flow {
                width: parent.width
                spacing: 6

                Repeater {
                    model: {
                        const o = offerView.offer
                        const out = []
                        if (o.channel === "beta" || o.channel === "alpha")
                            out.push({ text: InstanceWords.channel(o.channel), tone: Theme.warning })
                        else if (o.channel)
                            out.push({ text: qsTr("Release"), tone: Theme.textMuted })
                        if (o.published > 0)
                            out.push({ text: qsTr("Out %1").arg(Format.ago(o.published)), tone: Theme.textMuted })
                        const size = offerView.sizeText(o.size)
                        if (size.length > 0)
                            out.push({ text: size, tone: Theme.textMuted })
                        if (o.site)
                            out.push({ text: o.site === "curseforge" ? "CurseForge" : "Modrinth", tone: Theme.textMuted })
                        return out
                    }

                    Rectangle {
                        required property var modelData

                        width: factText.implicitWidth + 14
                        height: 20
                        radius: 5
                        color: Theme.alpha(modelData.tone, 0.12)

                        Label {
                            id: factText
                            anchors.centerIn: parent
                            text: parent.modelData.text
                            role: "caption"
                            color: parent.modelData.tone
                        }
                    }
                }
            }

            // The names as the site gives them, when the line above had to boil them down.
            Label {
                objectName: "offerFullNames"
                visible: (offerView.offer.fromFull || "") !== (offerView.offer.from || "") || (offerView.offer.toFull || "") !== (offerView.offer.to || "")
                width: parent.width
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                elide: Text.ElideNone
                role: "small"
                color: Theme.textDim
                text: qsTr("In full, yours is %1 and the new one is %2.").arg(offerView.offer.fromFull || "").arg(offerView.offer.toFull || "")
            }

            // Why it is held, in the words of whoever held it.
            Row {
                visible: offerView.offer.held === true
                width: parent.width
                spacing: 10

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - letGo.width - 10
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    role: "small"
                    color: Theme.textMuted
                    text: offerView.offer.heldReason ? qsTr("\"%1\", held %2.").arg(offerView.offer.heldReason).arg(Format.ago(offerView.offer.heldSince))
                                                     : qsTr("Update all leaves it as it is. No reason was given.")
                }
                Button {
                    id: letGo
                    objectName: "offerRelease"
                    property bool padArrows: true
                    Keys.onUpPressed: event => offerView.walk(event)
                    Keys.onDownPressed: event => offerView.walk(event)
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    iconName: "pin-off"
                    text: qsTr("Let go")
                    onClicked: offerView.content.release([offerView.item])
                }
            }
            Row {
                visible: offerView.offer.skipped === true
                width: parent.width
                spacing: 10

                Label {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - offerAgain.width - 10
                    wrapMode: Text.WordWrap
                    elide: Text.ElideNone
                    role: "small"
                    color: Theme.textMuted
                    text: (offerView.offer.crashSkipped ? offerView.offer.crashNote + " " : "") + qsTr("It is not counted or offered. A version newer than %1 is.").arg(offerView.offer.to)
                }
                Button {
                    id: offerAgain
                    objectName: "offerUnskip"
                    property bool padArrows: true
                    Keys.onUpPressed: event => offerView.walk(event)
                    Keys.onDownPressed: event => offerView.walk(event)
                    anchors.verticalCenter: parent.verticalCenter
                    size: "sm"
                    iconName: "rotate-ccw"
                    text: offerView.offer.crashSkipped ? qsTr("Try it again") : qsTr("Offer it again")
                    onClicked: offerView.content.unskipVersion(offerView.item)
                }
            }
            // A newer version than the one that was left out.
            Label {
                objectName: "offerCrashNote"
                visible: !offerView.offer.skipped && (offerView.offer.crashNote || "").length > 0
                width: parent.width
                wrapMode: Text.WordWrap
                elide: Text.ElideNone
                role: "small"
                color: Theme.textMuted
                text: qsTr("%1 This one is newer.").arg(offerView.offer.crashNote || "")
            }
            Label {
                visible: offerView.offer.packSet === true
                width: parent.width
                wrapMode: Text.WordWrap
                role: "small"
                color: Theme.textMuted
                text: qsTr("It came with the modpack, which decides its version. An update here lasts until the pack's next update puts the pack's own back.")
            }

            // What would go wrong, each in a sentence.
            Repeater {
                model: offerView.offer.risks || []

                Row {
                    required property var modelData

                    width: body.width
                    spacing: 8

                    Icon {
                        name: modelData.kind === "channel" ? "flask-conical" : modelData.kind === "browser" ? "globe" : "triangle-alert"
                        size: 13
                        color: modelData.kind === "channel" ? Theme.textMuted : Theme.warning
                        anchors.top: parent.top
                        anchors.topMargin: 2
                    }
                    Label {
                        width: parent.width - 21
                        wrapMode: Text.WordWrap
                        elide: Text.ElideNone
                        role: "small"
                        color: parent.modelData.kind === "channel" ? Theme.textMuted : Theme.text
                        text: parent.modelData.text
                    }
                }
            }

            // What it brings along, and what it no longer needs.
            Label {
                visible: (offerView.offer.adds || []).length > 0
                width: parent.width
                wrapMode: Text.WordWrap
                role: "small"
                color: Theme.text
                text: qsTr("Brings in %1, which it now needs.").arg((offerView.offer.adds || []).map(a => a.title).join(", "))
            }
            Label {
                visible: (offerView.offer.drops || []).length > 0
                width: parent.width
                wrapMode: Text.WordWrap
                role: "small"
                color: Theme.textMuted
                text: qsTr("No longer needs %1. Nothing else here does either; it stays until you remove it.").arg((offerView.offer.drops || []).map(a => a.title).join(", "))
            }

            // What its author says changed.
            Item {
                width: parent.width
                height: offerView.notes.state === "ready" ? notesText.height + (more.visible ? 26 : 0) : notesLine.height
                clip: true

                Label {
                    id: notesLine
                    visible: offerView.notes.state !== "ready"
                    width: parent.width
                    role: "small"
                    color: Theme.textDim
                    text: offerView.notes.state === "loading" ? qsTr("Reading what changed")
                        : offerView.notes.state === "failed" ? qsTr("What changed could not be loaded. It is read again when the details open next.")
                        : qsTr("Its author did not write down what changed.")
                }
                Text {
                    id: notesText
                    visible: offerView.notes.state === "ready"
                    width: parent.width
                    height: offerView.fullNotes || offerView.roomy ? implicitHeight : Math.min(implicitHeight, 150)
                    clip: true
                    text: offerView.notes.html || ""
                    textFormat: Text.RichText
                    wrapMode: Text.WordWrap
                    color: Theme.textMuted
                    linkColor: offerView.tint
                    font.family: Theme.fontUi
                    font.pixelSize: 12
                    lineHeight: 1.25
                    onLinkActivated: link => App.openExternal(link)
                }
                Button {
                    id: more
                    property bool padArrows: true
                    Keys.onUpPressed: event => offerView.walk(event)
                    Keys.onDownPressed: event => offerView.walk(event)
                    visible: !offerView.roomy && offerView.notes.state === "ready" && notesText.implicitHeight > 150
                    anchors.top: notesText.bottom
                    anchors.topMargin: 4
                    size: "sm"
                    variant: "ghost"
                    text: offerView.fullNotes ? qsTr("Show less") : qsTr("Read all of it")
                    onClicked: offerView.fullNotes = !offerView.fullNotes
                }
            }

            // Not this one, or not this version. Side by side when they fit, one under the other when not.
            Flow {
                id: choices
                visible: offerView.showActions && !offerView.offer.held && !offerView.offer.skipped && !offerView.holding
                width: parent.width
                spacing: 6

                Button {
                    objectName: "offerHold"
                    property bool padArrows: true
                    Keys.onUpPressed: event => offerView.walk(event)
                    Keys.onDownPressed: event => offerView.walk(event)
                    width: Math.min(implicitWidth, choices.width)
                    size: "sm"
                    variant: "ghost"
                    iconName: "pin"
                    text: qsTr("Hold at %1").arg(offerView.offer.from || "")
                    onClicked: {
                        if (offerView.reasonKey !== offerView.key)
                            reason.text = ""
                        offerView.reasonKey = offerView.key
                        offerView.holdKey = offerView.key
                        Qt.callLater(() => reason.forceActiveFocus())
                    }
                }
                Button {
                    objectName: "offerSkip"
                    property bool padArrows: true
                    Keys.onUpPressed: event => offerView.walk(event)
                    Keys.onDownPressed: event => offerView.walk(event)
                    width: Math.min(implicitWidth, choices.width)
                    size: "sm"
                    variant: "ghost"
                    iconName: "skip-forward"
                    text: qsTr("Skip %1").arg(offerView.offer.to || "")
                    onClicked: offerView.content.skipVersion(offerView.item)
                }
            }
            Row {
                visible: offerView.holding
                width: parent.width
                spacing: 6

                TextField {
                    id: reason
                    objectName: "holdReason"
                    width: parent.width - holdNow.width - holdCancel.width - 12
                    placeholderText: qsTr("Why, for later: breaks my waypoints")
                    onAccepted: holdNow.clicked()
                    Keys.onEscapePressed: offerView.holdKey = ""
                }
                Button {
                    id: holdNow
                    objectName: "holdConfirm"
                    property bool padArrows: true
                    Keys.onUpPressed: event => offerView.walk(event)
                    Keys.onDownPressed: event => offerView.walk(event)
                    size: "sm"
                    variant: "primary"
                    iconName: "pin"
                    text: qsTr("Hold")
                    onClicked: {
                        // Return in the field comes here too, also when its mod has just left the list.
                        if (!offerView.holding)
                            return
                        offerView.content.hold([offerView.item], reason.text)
                        reason.text = ""
                        offerView.holdKey = ""
                    }
                }
                Button {
                    id: holdCancel
                    property bool padArrows: true
                    Keys.onUpPressed: event => offerView.walk(event)
                    Keys.onDownPressed: event => offerView.walk(event)
                    size: "sm"
                    variant: "ghost"
                    text: qsTr("Cancel")
                    onClicked: offerView.holdKey = ""
                }
            }
        }
    }
}
