import QtQuick
import QtQuick.Controls

// The ten instruments by name, in one row that scrolls when it has to.
Flickable {
    id: strip
    contentWidth: Math.max(width, row.width + 32)
    contentHeight: height
    boundsBehavior: Flickable.StopAtBounds
    flickableDirection: Flickable.HorizontalFlick
    clip: true

    function reveal() {
        const tab = tabs.itemAt(backend.instrument)
        if (!tab || contentWidth <= width)
            return
        const left = row.x + tab.x - 40, right = row.x + tab.x + tab.width + 40
        if (left < contentX)
            contentX = Math.max(0, left)
        else if (right > contentX + width)
            contentX = Math.min(contentWidth - width, right - width)
    }
    Behavior on contentX { enabled: !strip.moving; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
    onWidthChanged: Qt.callLater(reveal)
    Connections {
        target: backend
        function onInstrumentChanged() { strip.reveal() }
    }

    Row {
        id: row
        x: Math.max(16, (strip.contentWidth - width) / 2)
        height: strip.height

        Repeater {
            id: tabs
            model: win.instruments
            delegate: Item {
                id: tab
                required property int index
                required property var modelData
                readonly property bool current: index === backend.instrument
                width: label.implicitWidth + 28
                height: row.height

                Label {
                    id: label
                    anchors.centerIn: parent
                    text: tab.modelData.name
                    font.pixelSize: 15
                    color: tab.current ? tab.modelData.color : hover.hovered ? theme.foreground : win.soft
                }
                Rectangle {
                    anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 12 }
                    width: tab.current ? label.width : 0
                    height: 2
                    color: tab.modelData.color
                    visible: width > 0
                    Behavior on width { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                }
                HoverHandler { id: hover }
                TapHandler { onTapped: backend.instrument = tab.index }
            }
        }
    }
}
