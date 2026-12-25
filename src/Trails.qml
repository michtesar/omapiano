import QtQuick

// Every note leaves a bar that rises from its key for as long as it is held.
// Finished bars never change: the whole sheet they lie on moves as one, so a
// frame costs a single translation and the few bars still growing.
Item {
    id: trails
    readonly property real speed: 105 // pixels a second
    property real clock: 0
    property int alive: 0
    property int next: 0
    property var growing: ({})

    // The view's two ends are passed in so that bindings follow them.
    function edgeOf(note: int, lowest: int, whites: int): real { return backend.keys.left(note) * width }
    function breadthOf(note: int, whites: int): real { return backend.keys.breadth(note) * width }

    FrameAnimation {
        running: trails.alive > 0
        onTriggered: {
            trails.clock += Math.min(frameTime, .1)
            let alive = 0
            for (let i = 0; i < bars.count; ++i) {
                const bar = bars.itemAt(i)
                if (!bar.used)
                    continue
                if (bar.end >= 0 && (trails.clock - bar.end) * trails.speed > trails.height)
                    bar.used = false
                else
                    ++alive
            }
            trails.alive = alive
            if (alive === 0)
                trails.clock = 0
        }
    }

    Connections {
        target: backend
        function onPressed(note) {
            const bar = bars.itemAt(trails.next)
            if (bar.used && bar.end < 0)
                delete trails.growing[bar.note]
            trails.next = (trails.next + 1) % bars.count
            bar.note = note
            bar.hue = win.hue
            bar.start = trails.clock
            bar.end = -1
            bar.used = true
            trails.growing[note] = bar
            trails.alive++
        }
        function onReleased(note) {
            const bar = trails.growing[note]
            if (bar) {
                bar.end = trails.clock
                delete trails.growing[note]
            }
        }
    }

    // A thread of a line at every C keeps the eye level with the keys below.
    Repeater {
        model: 8
        delegate: Rectangle {
            required property int index
            readonly property int note: 24 + index * 12
            visible: note > backend.keys.lowest && note <= backend.keys.highest
            x: Math.round(trails.edgeOf(note, backend.keys.lowest, backend.keys.whites))
            width: 1
            height: trails.height
            color: win.mix(theme.background, theme.foreground, .07)
        }
    }

    Item {
        width: parent.width
        height: parent.height
        y: -trails.clock * trails.speed

        Repeater {
            id: bars
            model: 128
            delegate: Rectangle {
                property bool used: false
                property int note: 60
                property color hue
                property real start: 0
                property real end: -1
                readonly property bool black: [1, 3, 6, 8, 10].includes(note % 12)
                readonly property real edge: trails.edgeOf(note, backend.keys.lowest, backend.keys.whites)
                readonly property real breadth: trails.breadthOf(note, backend.keys.whites)
                visible: used
                x: Math.round(edge + (black ? 0 : breadth * .18))
                width: Math.round(breadth * (black ? 1 : .64))
                y: trails.height + start * trails.speed
                height: Math.max(2, ((end < 0 ? trails.clock : end) - start) * trails.speed)
                radius: Math.min(4, theme.radius)
                color: black ? win.mix(theme.background, hue, .72) : hue
            }
        }
    }
}
