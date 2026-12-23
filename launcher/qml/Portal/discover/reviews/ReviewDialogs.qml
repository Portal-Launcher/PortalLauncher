import QtQuick
import Portal
import Portal.Backend
import "../../friends"
import "ReviewWords.js" as Words

// Reporting a review, and a maker's answer to one.
Item {
    id: both

    property var review: null
    property string what: "words"
    property var answered: null
    property alias report: reportDialog
    property string why: ""

    function begin(words) {
        area.text = words
        answerDialog.open()
        area.forceActiveFocus(Qt.OtherFocusReason)
    }

    // The form stays, with its words, until the answer is really in. By then it may be open for another review.
    Connections {
        target: Reviews
        function onAnswerKept(review) {
            if (both.answered !== null && both.answered.id === review.id)
                answerDialog.close()
        }
    }

    Dialog {
        id: reportDialog
        objectName: "reviewReport"
        title: both.what === "reply" ? qsTr("Report the maker's answer") : qsTr("Report this review")
        subtitle: qsTr("The owner of Portal reads every report. Whoever wrote it is not told who sent it.")
        onAboutToShow: both.why = ""

        Column {
            width: parent.width
            spacing: 6

            Repeater {
                model: Words.whys()

                Rectangle {
                    id: row
                    required property var modelData
                    readonly property bool on: both.why === modelData.key
                    width: parent.width
                    height: 38
                    radius: Theme.radius
                    color: on ? Theme.accentWash : near.hovered ? Theme.hover : Theme.raised
                    border.width: 1
                    border.color: on ? Theme.accentLine : Theme.line
                    activeFocusOnTab: true

                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checked: on
                    Accessible.onPressAction: both.why = modelData.key
                    Keys.onSpacePressed: both.why = modelData.key
                    Keys.onReturnPressed: both.why = modelData.key

                    HoverHandler {
                        id: near
                        cursorShape: Qt.PointingHandCursor
                    }
                    TapHandler {
                        onTapped: both.why = row.modelData.key
                    }
                    Label {
                        x: 12
                        width: parent.width - 24
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.label
                    }
                    FocusRing {
                        visible: row.activeFocus
                        ringRadius: row.radius
                    }
                }
            }
        }
        actions: [
            Button {
                text: qsTr("Cancel")
                onClicked: reportDialog.close()
            },
            Button {
                variant: "primary"
                enabled: both.why !== ""
                text: qsTr("Report")
                onClicked: {
                    Reviews.report(both.review, both.why, both.what)
                    reportDialog.close()
                }
            }
        ]
    }

    Dialog {
        id: answerDialog
        objectName: "reviewAnswer"
        title: qsTr("Answer as the maker")
        subtitle: qsTr("One answer, for everybody who can read the review. Players trust a maker who thanks, explains or fixes.")

        ShareTextArea {
            id: area
            width: parent.width
            implicitHeight: Math.max(120, contentHeight + topPadding + bottomPadding)
            placeholderText: qsTr("Your answer")
            readOnly: Reviews.sending
            onTextChanged: if (length > 1000) remove(1000, length)
        }
        actions: [
            Button {
                visible: both.answered !== null && both.answered.reply !== undefined
                variant: "dangerQuiet"
                enabled: !Reviews.sending
                text: qsTr("Remove it")
                onClicked: Reviews.answer(both.answered, "")
            },
            Button {
                text: qsTr("Cancel")
                onClicked: answerDialog.close()
            },
            Button {
                variant: "primary"
                busy: Reviews.sending
                enabled: area.text.trim() !== ""
                text: qsTr("Answer")
                onClicked: Reviews.answer(both.answered, area.text.trim())
            }
        ]
    }
}
