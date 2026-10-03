import QtQuick
import Portal
import Portal.Backend
import Portal.Skin

// Renderer probe, replaced by the real page.
Item {
    id: page

    readonly property url skins: App.labRoot + "art/skins/"
    readonly property url capes: App.labRoot + "art/capes/"

    Rectangle {
        anchors.fill: parent
        color: Theme.window
    }

    Row {
        x: 20
        y: 20
        spacing: 12

        Rectangle {
            width: 380
            height: 520
            radius: 12
            color: Theme.sunken

            SkinView {
                id: big
                objectName: "probeBig"
                anchors.fill: parent
                source: page.skins + "account.png"
                capeSource: page.capes + "vortex.png"
                floor: true
                interactive: true
                yaw: 28
                pitch: 9
                homeYaw: 28
                homePitch: 9
                floorColor: Theme.raised
                floorSideColor: Theme.surface
                floorLineColor: Theme.lineStrong
                placeholderColor: Theme.hover
                onDraggingChanged: console.log("drag", dragging, yaw.toFixed(1), pitch.toFixed(1))
                onAnimatingChanged: console.log("animating", animating, yaw.toFixed(1))
            }
        }

        Grid {
            columns: 4
            spacing: 8

            Repeater {
                model: [
                    { skin: "moss-ranger.png", slim: true, yaw: 25, pose: "stand", cape: "" },
                    { skin: "copper-diver.png", slim: false, yaw: -30, pose: "stand", cape: "" },
                    { skin: "night-baker.png", slim: false, yaw: 150, pose: "stand", cape: "ember.png" },
                    { skin: "ember-knight.png", slim: false, yaw: 205, pose: "walk", cape: "ember.png" },
                    { skin: "pixel-fox.png", slim: true, yaw: 0, pose: "wave", cape: "" },
                    { skin: "old-timer.png", slim: false, yaw: 25, pose: "run", cape: "tide.png" },
                    { skin: "account.png", slim: false, yaw: 180, pose: "stand", cape: "vortex.png", elytra: true },
                    { skin: "", slim: false, yaw: 25, pose: "idle", cape: "" }
                ]

                Rectangle {
                    required property var modelData
                    width: 150
                    height: 250
                    radius: 12
                    color: Theme.surface

                    SkinView {
                        anchors.fill: parent
                        source: modelData.skin ? page.skins + modelData.skin : ""
                        capeSource: modelData.cape ? page.capes + modelData.cape : ""
                        slim: modelData.slim
                        yaw: modelData.yaw
                        pitch: 8
                        pose: modelData.pose
                        showElytra: modelData.elytra === true
                        paused: true
                        placeholderColor: Theme.hover
                    }
                }
            }
        }
    }
}
