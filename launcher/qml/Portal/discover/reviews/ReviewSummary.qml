import QtQuick
import Portal
import Portal.Backend

// What everybody together thinks of a project. Below ten answers there is no number: a few friends are not a verdict.
Item {
    id: summary

    property var rating: ({})
    readonly property bool known: rating.of10 !== undefined

    implicitHeight: known ? Math.max(figure.height, words.height) : none.height

    Accessible.role: Accessible.StaticText
    Accessible.name: known ? qsTr("%1 in 10 recommend it, from about %2 players").arg(rating.of10).arg(rating.about) : none.text

    Row {
        id: figure
        visible: summary.known
        spacing: 10

        Label {
            id: number
            text: summary.known ? summary.rating.of10 : ""
            role: "display"
            font.pixelSize: 52
            height: 58
            verticalAlignment: Text.AlignVCenter
        }
        Column {
            id: words
            anchors.verticalCenter: number.verticalCenter
            spacing: 2

            Label {
                text: qsTr("in 10 recommend it")
                role: "title"
            }
            Label {
                text: summary.known ? qsTr("About %1 players answered").arg(Number(summary.rating.about).toLocaleString(Qt.locale(), "f", 0)) : ""
                color: Theme.textMuted
            }
            Label {
                visible: summary.rating.lately !== undefined
                text: summary.rating.lately > summary.rating.of10 ? qsTr("Lately more: %1 in 10").arg(summary.rating.lately) : qsTr("Lately fewer: %1 in 10").arg(summary.rating.lately || 0)
                color: summary.rating.lately > summary.rating.of10 ? Theme.positive : Theme.warning
            }
        }
    }
    Label {
        id: none
        visible: !summary.known
        width: parent.width
        text: qsTr("Too few players have rated it to say what most think.")
        color: Theme.textMuted
        wrapMode: Text.WordWrap
    }
}
