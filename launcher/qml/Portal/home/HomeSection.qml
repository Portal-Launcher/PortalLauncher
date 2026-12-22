import QtQuick
import Portal

// The heading of a part of Home, with the room under it that its content starts after.
Item {
    id: section

    property string title
    // A count beside the name, and the line under it that says why these are here.
    property string detail: ""
    property alias reason: heading.reason
    default property alias actions: heading.tools

    implicitHeight: heading.height + 14

    SectionHeading {
        id: heading
        width: parent.width
        title: section.detail.length > 0 ? section.title + "  " + section.detail : section.title
    }
}
