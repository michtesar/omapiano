import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1180
    height: 680
    minimumWidth: 720
    minimumHeight: 440
    visible: true
    title: "Omapiano"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: hue
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft

    // In the engine's order. Each instrument plays in a color of the theme.
    readonly property var instruments: [
        { name: qsTr("Piano"), color: theme.accent },
        { name: qsTr("Electric piano"), color: theme.colors.orange },
        { name: qsTr("Organ"), color: theme.colors.red },
        { name: qsTr("Guitar"), color: theme.colors.yellow },
        { name: qsTr("Harp"), color: theme.colors.magenta },
        { name: qsTr("Bass"), color: theme.colors.blue },
        { name: qsTr("Strings"), color: theme.colors.red },
        { name: qsTr("Brass"), color: theme.colors.yellow },
        { name: qsTr("Flute"), color: theme.colors.green },
        { name: qsTr("Vibraphone"), color: theme.colors.cyan }
    ]
    readonly property color hue: instruments[backend.instrument].color
    // Quiet text that still reads on the theme's background.
    readonly property color soft: mix(theme.background, theme.foreground, .68)
    readonly property color line: mix(theme.background, theme.foreground, .14)
    // 0 loading, 1 everything, 2 no concert piano, 3 nothing but it, 4 nothing.
    readonly property bool silent: backend.sounds === 4 || (backend.sounds === 3 && backend.instrument !== 0)
    readonly property string missing: backend.sounds === 2 ? qsTr("The concert piano isn't installed, so a simpler one plays. Run bin/get-piano to add it.")
                                    : silent ? qsTr("This instrument has no recordings. Install the package soundfont-fluid.") : ""
    property string notice: ""
    property bool played: false

    function mix(a: color, b: color, t: real): color {
        return Qt.rgba(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1)
    }

    function toggleFullScreen() {
        visibility = visibility === Window.FullScreen ? Window.Windowed : Window.FullScreen
    }
    // Perceived brightness, 0 to 1.
    function brightness(c: color): real { return .299 * c.r + .587 * c.g + .114 * c.b }

    Shortcut { sequence: "F1"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+?"; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Right"; onActivated: backend.instrument = (backend.instrument + 1) % win.instruments.length }
    Shortcut { sequence: "Left"; onActivated: backend.instrument = (backend.instrument + win.instruments.length - 1) % win.instruments.length }
    Shortcut { sequence: "Up"; onActivated: backend.octave++ }
    Shortcut { sequence: "Down"; onActivated: backend.octave-- }
    Shortcut { sequence: "Ctrl+Up"; onActivated: backend.volume += .05 }
    Shortcut { sequence: "Ctrl+Down"; onActivated: backend.volume -= .05 }
    Shortcut { sequences: ["Ctrl++", "Ctrl+="]; onActivated: backend.span-- }
    Shortcut { sequence: "Ctrl+-"; onActivated: backend.span++ }
    Shortcut { sequence: "Ctrl+L"; onActivated: backend.letters = !backend.letters }
    Shortcut { sequence: "Ctrl+R"; onActivated: backend.toggleRecording() }
    Shortcut { sequence: "Escape"; enabled: !help.opened; onActivated: backend.silence() }
    Shortcut {
        sequence: "F11"
        onActivated: win.toggleFullScreen()
    }

    Binding { target: backend.typing; property: "listening"; value: !help.visible }

    Connections {
        target: backend
        function onNotice(text) {
            win.notice = text
            noticeTimer.restart()
        }
        function onPressed() { win.played = true }
    }
    Timer { id: noticeTimer; interval: 5000; onTriggered: win.notice = "" }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        InstrumentStrip {
            id: strip
            objectName: "strip"
            anchors { top: parent.top; left: parent.left; right: parent.right }
            height: 68
        }

        Controls {
            id: controls
            objectName: "controls"
            anchors { top: strip.bottom; left: parent.left; right: parent.right }
            height: 72
        }

        // The air above the keys, where notes rise and the chord is named.
        Item {
            id: air
            anchors { top: controls.bottom; left: parent.left; right: parent.right; bottom: piano.top }
            clip: true

            Trails {
                anchors.fill: parent
            }

            // Notes fade into the background as they climb.
            Rectangle {
                anchors { top: parent.top; left: parent.left; right: parent.right }
                height: parent.height * .7
                gradient: Gradient {
                    GradientStop { position: 0; color: theme.background }
                    GradientStop { position: .5; color: Qt.alpha(theme.background, .80) }
                    GradientStop { position: 1; color: Qt.alpha(theme.background, 0) }
                }
            }

            ChordName {
                objectName: "chord"
                anchors.horizontalCenter: parent.horizontalCenter
                y: Math.max(4, parent.height * .26 - height / 2)
                size: Math.max(40, Math.min(112, parent.height * .34))
            }

            Label {
                objectName: "message"
                anchors.centerIn: parent
                width: Math.min(parent.width - 48, 560)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                lineHeight: 1.3
                font.pixelSize: 18
                color: backend.soundError || backend.sounds >= 3 ? theme.colors.red : win.soft
                visible: opacity > 0
                opacity: backend.soundError || win.silent || !win.played ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: 200 } }
                text: backend.soundError ? qsTr("No sound: %1. Trying again.").arg(backend.soundError)
                    : win.missing !== "" ? win.missing : qsTr("Play with your fingers. The nearer the front edge, the louder.")
            }

            Label {
                objectName: "notice"
                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 14 }
                visible: win.notice !== ""
                text: win.notice
                color: theme.foreground
                padding: 10
                leftPadding: 16
                rightPadding: 16
                background: Rectangle {
                    color: win.mix(theme.background, theme.foreground, .08)
                    border.color: win.line
                    radius: theme.radius
                }
            }
        }

        Piano {
            id: piano
            objectName: "piano"
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            // A real white key is about six times as long as it is wide, which
            // is more than most windows have room for.
            height: Math.round(Math.max(170, Math.min((win.height - 140) * .62, width / backend.keys.whites * 5)))
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 28
        background: Rectangle {
            color: theme.background
            border.color: win.mix(theme.background, theme.foreground, .25)
            radius: theme.radius
        }

        GridLayout {
            columns: 2
            columnSpacing: 28
            rowSpacing: 9
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "Z – /   Q – ]", action: qsTr("Play, black keys in the rows above") },
                    { keys: "Shift", action: qsTr("Play louder") },
                    { keys: "Space", action: qsTr("Hold the pedal; on the organ, spin the speaker") },
                    { keys: "←   →", action: qsTr("Change the instrument") },
                    { keys: "Ctrl 1 – 0", action: qsTr("Pick an instrument") },
                    { keys: "↑   ↓", action: qsTr("Move by an octave") },
                    { keys: "Ctrl +   −", action: qsTr("Show fewer or more keys") },
                    { keys: "Ctrl ↑   ↓", action: qsTr("Louder or quieter") },
                    { keys: "Ctrl L", action: qsTr("Show or hide the letters") },
                    { keys: "Ctrl R", action: qsTr("Start or stop recording") },
                    { keys: "Esc", action: qsTr("Stop every sound") },
                    { keys: "F11", action: qsTr("Full screen") },
                    { keys: "F1", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Ctrl Q", action: qsTr("Quit") }
                ]
                delegate: Item {
                    id: row
                    required property var modelData
                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    implicitWidth: 132 + actionLabel.implicitWidth
                    implicitHeight: actionLabel.implicitHeight

                    Label {
                        anchors.left: parent.left
                        text: row.modelData.keys
                        color: win.hue
                    }
                    Label {
                        id: actionLabel
                        anchors { left: parent.left; leftMargin: 132 }
                        text: row.modelData.action
                    }
                }
            }
        }
    }
}
