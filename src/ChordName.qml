import QtQuick
import QtQuick.Controls

// The chord under the fingers, set the way a lead sheet prints it. It stays a
// moment after the keys come up and then fades.
Item {
    id: chord
    required property int size
    readonly property string text: root.text + quality.text + bass.text
    implicitWidth: letters.width
    implicitHeight: letters.height
    opacity: 0

    Connections {
        target: backend
        function onChordChanged() {
            if (backend.chordRoot === "") {
                fade.restart()
                return
            }
            fade.stop()
            chord.opacity = 1
            root.text = backend.chordRoot
            quality.text = backend.chordQuality
            bass.text = backend.chordBass === "" ? "" : "/" + backend.chordBass
        }
    }
    SequentialAnimation {
        id: fade
        PauseAnimation { duration: 700 }
        NumberAnimation { target: chord; property: "opacity"; to: 0; duration: 500; easing.type: Easing.InOutQuad }
    }

    // Chord names read from the left in every language.
    Row {
        id: letters
        LayoutMirroring.enabled: false
        LayoutMirroring.childrenInherit: true
        Label { id: root; font.pixelSize: chord.size; font.weight: Font.Light }
        Label {
            id: quality
            y: chord.size * .10
            leftPadding: text === "" ? 0 : chord.size * .02
            font.pixelSize: Math.round(chord.size * .52)
        }
        Label { id: bass; font.pixelSize: chord.size; font.weight: Font.Light; color: win.soft }
    }
}
