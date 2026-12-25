import QtQuick
import QtQuick.Controls
import Omapiano

// The keyboard. White keys take the lighter of the theme's two main colors and
// black keys the darker, so it looks right on light themes and dark ones.
Item {
    id: piano
    readonly property color ivory: theme.light ? win.mix(theme.background, "#ffffff", .55)
                                               : win.mix(theme.colors.bright_foreground || theme.foreground, "#ffffff", .22)
    readonly property color ebony: theme.light ? win.mix(theme.foreground, "#000000", .25)
                                               : win.mix(theme.background, "#000000", .32)
    // White keys stay white under any color; it only tints them.
    readonly property color ivoryDown: win.mix(ivory, win.hue, .78)
    readonly property color ebonyDown: win.mix(ebony, win.hue, .80)
    readonly property real blackHeight: Math.round((height - 3) * .63)
    readonly property int corner: Math.max(2, Math.min(5, theme.radius))

    clip: true

    Rectangle { anchors.fill: parent; color: piano.ebony }

    Item {
        id: bed
        anchors { fill: parent; topMargin: 3 }

        Repeater {
            model: backend.keys
            delegate: Item {
                id: key
                required property int note
                required property bool black
                required property real leftEdge
                required property real breadth
                required property bool down
                required property string letter
                readonly property real edge: Math.round(leftEdge * bed.width)

                objectName: "key" + note
                x: edge
                width: Math.round((leftEdge + breadth) * bed.width) - edge
                height: black ? piano.blackHeight : bed.height
                z: black ? 1 : 0
                visible: x + width > 0 && x < bed.width

                Rectangle {
                    id: face
                    anchors { fill: parent; leftMargin: key.black ? 0 : .5; rightMargin: key.black ? 0 : .5; bottomMargin: key.black ? 0 : 2 }
                    bottomLeftRadius: piano.corner
                    bottomRightRadius: piano.corner
                    border.width: key.black || theme.light ? 1 : 0
                    border.color: key.black ? win.mix(piano.ebony, "#000000", .5) : win.mix(piano.ivory, piano.ebony, .22)
                    // Down at once, up a little slower, as a key moves.
                    property real press: key.down ? 1 : 0
                    Behavior on press { enabled: !key.down; NumberAnimation { duration: 110; easing.type: Easing.OutQuad } }
                    readonly property color body: key.black ? win.mix(piano.ebony, piano.ebonyDown, press)
                                                            : win.mix(piano.ivory, piano.ivoryDown, press)
                    gradient: Gradient {
                        GradientStop { position: 0; color: win.mix(face.body, "#000000", key.black ? 0 : .16) }
                        GradientStop { position: key.black ? .8 : .28; color: face.body }
                        GradientStop { position: 1; color: key.black ? win.mix(face.body, "#000000", .3) : face.body }
                    }
                }

                // The lit upper face of a black key; it shortens as the key tips.
                Rectangle {
                    visible: key.black
                    x: Math.round(parent.width * .16)
                    width: parent.width - 2 * x
                    height: parent.height - (key.down ? 6 : 13)
                    bottomLeftRadius: piano.corner - 1
                    bottomRightRadius: piano.corner - 1
                    color: win.mix(face.body, "#ffffff", theme.light ? .10 : .07)
                }

                Label {
                    anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: key.black ? 18 : 30 }
                    visible: text !== "" && key.width > 13
                    text: key.letter
                    font.pixelSize: Math.min(15, Math.max(10, key.width * .42))
                    color: key.black ? win.mix(face.body, "#ffffff", .62) : win.mix(face.body, piano.ebony, .66)
                }
                Label {
                    anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 10 }
                    visible: !key.black && key.note % 12 === 0 && key.width > 18
                    text: "C" + (key.note / 12 - 1)
                    font.pixelSize: 11
                    color: win.mix(face.body, piano.ebony, .55)
                }
            }
        }

        TouchSurface {
            objectName: "surface"
            anchors.fill: parent
            keys: backend.keys
            onPressed: (note, velocity) => backend.press(note, velocity)
            onReleased: note => backend.release(note)
        }
    }

    // The strip of felt where the keys meet the case.
    Rectangle {
        width: parent.width
        height: 3
        color: win.hue
        Behavior on color { ColorAnimation { duration: 160 } }
    }
}
