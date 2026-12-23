import QtQuick
import QtQuick.Templates as T
import Portal
import Portal.Backend
import "ReviewWords.js" as Words

// Recommend or don't, one press each. Both weigh the same until one is pressed; pressing it again takes the answer back.
// `resting` leaves only the answer already given, with its words, for a list where the buttons come up on the row that
// is pointed at. Whoever has not played it long enough hears how long is left.
//
//     RateButtons { hit: ({ id: "AANobbMI", type: "mod" }) }
Row {
    id: rate

    property var hit: null
    property bool resting: false
    property bool roomy: true          // with words on both; without, the words are in the tip
    property bool large: false
    // A list hands the keyboard over itself.
    property bool stops: true

    readonly property var mine: hit && Reviews.revision >= 0 ? Reviews.mine(hit) : ({})
    readonly property int answer: mine.answer > 1 ? 3 : mine.answer || 0
    // How long it was played follows from which instances have it, and those are read bit by bit after the start.
    readonly property var played: hit && !resting && Reviews.revision >= 0 && Discover.revision >= 0 ? Reviews.played(hit) : ({ left: 0, instances: 1 })
    readonly property bool ready: answer > 0 || played.left === 0
    readonly property string wait: ready ? "" : played.instances === 0 ? qsTr("Play it for half an hour and you can rate it.")
        : played.left === 1 ? qsTr("Play 1 more minute to rate it.") : qsTr("Play %1 more minutes to rate it.").arg(played.left)

    signal said(int answer)

    spacing: large ? 10 : 4

    Repeater {
        model: [3, 1]

        T.AbstractButton {
            id: thumb
            required property int modelData
            readonly property bool on: rate.answer === modelData
            readonly property var words: on ? Words.answer(modelData) : Words.choice(modelData)

            objectName: modelData === 3 ? "rateYes" : "rateNo"
            visible: !rate.resting || on
            enabled: rate.ready
            implicitWidth: line.implicitWidth + (rate.large ? 34 : 20)
            implicitHeight: rate.large ? 46 : 28
            hoverEnabled: true
            focusPolicy: rate.stops ? Qt.StrongFocus : Qt.NoFocus

            Accessible.role: Accessible.RadioButton
            Accessible.name: words.label
            Accessible.checked: on
            Accessible.onPressAction: thumb.click()
            Keys.onReturnPressed: thumb.click()
            Keys.onEnterPressed: thumb.click()
            onClicked: {
                const answer = on ? 0 : modelData
                // Words hang on it: they are asked about, never dropped with a thumb.
                if (on && (rate.mine.words || "").length > 0) {
                    takeBack.open()
                    return
                }
                Reviews.say(rate.hit, answer)
                rate.said(answer)
            }

            background: Rectangle {
                radius: rate.large ? Theme.radius : 7
                color: rate.resting ? "transparent"
                     : thumb.on ? (thumb.modelData === 3 ? Theme.accentWash : Theme.hover)
                     : thumb.down ? Theme.pressed : thumb.hovered ? Theme.hover : rate.large ? Theme.raised : "transparent"
                border.width: rate.resting ? 0 : 1
                border.color: thumb.on ? (thumb.modelData === 3 ? Theme.accentLine : Theme.lineStrong) : Theme.line
                opacity: thumb.enabled ? 1 : 0.55
                Behavior on color { ColorAnimation { duration: Theme.instant } }
                FocusRing { visible: thumb.visualFocus; ringRadius: parent.radius }
            }
            contentItem: Item {
                Row {
                    id: line
                    anchors.centerIn: parent
                    spacing: rate.large ? 9 : 6

                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: thumb.words.icon
                        size: rate.large ? 18 : 14
                        color: !thumb.enabled ? Theme.textDisabled : thumb.on && thumb.modelData === 3 ? Theme.accentText : thumb.on ? Theme.text : Theme.textMuted
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: rate.roomy || thumb.on
                        text: thumb.words.label
                        role: rate.large ? "strong" : "small"
                        color: !thumb.enabled ? Theme.textDisabled : thumb.on ? Theme.text : Theme.textMuted
                    }
                }
            }
            LazyDialog {
                id: takeBack
                dialog: Dialog {
                    id: takeBackDialog
                    objectName: "rateTakeBack"
                    title: qsTr("Remove your review?")
                    subtitle: qsTr("You wrote something with this answer. Taking it back removes both, for good.")
                    actions: [
                        Button {
                            text: qsTr("Keep it")
                            onClicked: takeBackDialog.close()
                        },
                        Button {
                            objectName: "rateTakeBackConfirm"
                            variant: "danger"
                            text: qsTr("Remove")
                            onClicked: {
                                takeBackDialog.close()
                                Reviews.remove(rate.mine)
                                rate.said(0)
                            }
                        }
                    ]
                }
            }
            Tip {
                // Above: the row below has the same buttons in the same place.
                side: "top"
                text: thumb.on ? qsTr("Press again to take it back") : rate.roomy ? "" : thumb.words.label
                shown: thumb.hovered && text.length > 0 && !rate.resting
            }
        }
    }
}
