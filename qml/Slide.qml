import QtQuick 2.0

// a card with a value from 0 to 100 %, set by a finger anywhere along its track. It is told when the finger is lifted
Card {
    id: me
    property string name: ""
    property string hint: ""
    property int now: 0
    property int drag: 0
    property int shown: area.pressed ? drag : now
    signal picked(int value)
    Column {
        anchors { left: parent.left; leftMargin: 24; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text { text: me.name; color: plane.ink; font.pixelSize: 27 }
        Text { objectName: me.objectName + "Hint"; text: me.hint; color: plane.soft; font.pixelSize: 21 }
    }
    Item {
        id: track
        objectName: me.objectName + "Track"
        anchors { left: parent.left; leftMargin: 272; right: parent.right; rightMargin: 124; top: parent.top; bottom: parent.bottom }
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 12; radius: 6; color: plane.line }
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width * me.shown / 100; height: 12; radius: 6; color: plane.primary }
        Rectangle { x: parent.width * me.shown / 100 - width / 2; anchors.verticalCenter: parent.verticalCenter; width: area.pressed ? 46 : 38; height: width; radius: width / 2; color: plane.primary }
    }
    Text { objectName: me.objectName + "Value"; anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter } text: me.shown + "%"; color: plane.ink; font.pixelSize: 27 }
    MouseArea {
        id: area
        anchors { fill: track; leftMargin: -22; rightMargin: -22 }
        function follow(x) { me.drag = Math.max(0, Math.min(100, Math.round((x - 22) * 100 / track.width))); }
        onPressed: follow(mouse.x)
        onPositionChanged: follow(mouse.x)
        onReleased: { if (me.drag !== me.now) me.picked(me.drag); }
    }
}
