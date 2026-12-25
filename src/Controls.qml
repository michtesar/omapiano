import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The octave, the pedal, the sliders and the recorder.
Item {
    id: controls
    // On a narrow window the labels go first, then the room.
    readonly property bool roomy: width > 1040
    readonly property bool tight: width < 860

    // Everything here is big enough for a thumb.
    component Press: AbstractButton {
        id: press
        property bool lit: false
        property color tint: win.hue
        implicitHeight: 60
        implicitWidth: Math.max(60, caption.implicitWidth + 36)
        focusPolicy: Qt.NoFocus
        opacity: enabled ? 1 : .35
        background: Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: theme.radius
            color: press.lit ? press.tint : press.pressed ? win.mix(theme.background, theme.foreground, .16)
                 : press.hovered ? win.mix(theme.background, theme.foreground, .08) : "transparent"
            border.color: press.lit ? press.tint : win.mix(theme.background, theme.foreground, .22)
        }
        contentItem: Label {
            id: caption
            text: press.text
            font.pixelSize: 16
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            color: press.lit ? (win.brightness(press.tint) > .45 ? "black" : "white") : theme.foreground
        }
    }

    component Fader: RowLayout {
        id: fader
        property alias text: name.text
        property alias value: slider.value
        signal moved(value: real)
        spacing: 6
        Label { id: name; visible: controls.roomy; color: win.soft; font.pixelSize: 16 }
        Slider {
            id: slider
            Layout.fillWidth: true
            Layout.preferredWidth: 120
            Layout.minimumWidth: 70
            Layout.preferredHeight: 60
            focusPolicy: Qt.NoFocus
            onMoved: fader.moved(value)
            background: Rectangle {
                x: slider.leftPadding
                y: (slider.height - height) / 2
                width: slider.availableWidth
                height: 6
                radius: Math.min(3, theme.radius)
                color: win.mix(theme.background, theme.foreground, .18)
                Rectangle {
                    x: slider.mirrored ? parent.width - width : 0
                    width: slider.position * parent.width
                    height: parent.height
                    radius: parent.radius
                    color: win.hue
                }
            }
            handle: Rectangle {
                x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
                y: (slider.height - height) / 2
                width: 28
                height: 28
                radius: 14
                color: win.hue
                border { width: slider.pressed ? 6 : 0; color: win.mix(theme.background, win.hue, .5) }
            }
        }
    }

    RowLayout {
        anchors { fill: parent; leftMargin: 10; rightMargin: 10 }
        spacing: 4

        Press {
            objectName: "octaveDown"
            text: "‹"
            enabled: backend.octave > 1
            Accessible.name: qsTr("Octave down")
            onClicked: backend.octave--
        }
        Press {
            objectName: "octaveUp"
            text: "›"
            enabled: backend.octave < 5
            Accessible.name: qsTr("Octave up")
            onClicked: backend.octave++
        }
        Item { Layout.preferredWidth: 8 }
        // Wider keys, or more of them.
        Press {
            objectName: "widerKeys"
            text: "+"
            enabled: backend.span > 2
            Accessible.name: qsTr("Bigger keys")
            onClicked: backend.span--
        }
        Press {
            objectName: "moreKeys"
            text: "−"
            enabled: backend.span < 7
            Accessible.name: qsTr("More keys")
            onClicked: backend.span++
        }
        Item { Layout.preferredWidth: 8 }
        Press {
            objectName: "pedal"
            text: backend.rotary ? qsTr("Rotary") : qsTr("Pedal")
            lit: backend.pedal
            onClicked: backend.pedal = !backend.pedal
        }

        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 0
            leftPadding: 12
            rightPadding: 12
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: backend.keyboards
            font.pixelSize: 14
            color: win.soft
        }

        Fader {
            objectName: "room"
            visible: !controls.tight
            Layout.maximumWidth: 210
            text: qsTr("Room")
            value: backend.room
            onMoved: value => backend.room = value
        }
        Item { Layout.preferredWidth: 6 }
        Fader {
            objectName: "volume"
            Layout.maximumWidth: 230
            text: qsTr("Volume")
            value: backend.volume
            onMoved: value => backend.volume = value
        }
        Item { Layout.preferredWidth: 6 }
        Press {
            objectName: "record"
            readonly property int seconds: backend.recordedSeconds
            tint: theme.colors.red
            lit: backend.recording
            text: backend.recording ? Math.floor(seconds / 60) + ":" + String(seconds % 60).padStart(2, "0") : qsTr("Record")
            onClicked: backend.toggleRecording()
        }
        Press {
            objectName: "fullScreen"
            text: "⛶"
            lit: win.visibility === Window.FullScreen
            Accessible.name: qsTr("Full screen")
            onClicked: win.toggleFullScreen()
        }
    }
}
