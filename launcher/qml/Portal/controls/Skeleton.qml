import QtQuick
import Portal

// Keep loading placeholders steady so lists do not flash while requests finish.
Rectangle {
    id: skeleton

    radius: Theme.radiusSm
    color: Theme.raised

}
