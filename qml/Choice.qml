import QtQuick 2.0

// a line of settings: its name, and the values side by side in one frame, the one that is used filled; or a switch for on and off
Card {
    id: me
    property string name: ""
    property string hint: ""
    property variant values: []
    property variant texts: []
    property bool flip: false
    property int now: 0
    property int what: 0
    property bool own: false                       // true: the page itself sees to what is chosen
    signal picked(int value)
    height: 62
    Text { x: 24; height: parent.height - (me.hint === "" ? 0 : 24); verticalAlignment: Text.AlignVCenter; text: me.name; color: plane.ink; font.pixelSize: 26 }
    Text { x: 24; y: 35; text: me.hint; color: plane.soft; font.pixelSize: 19 }
    Rectangle {
        visible: !me.flip
        anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
        width: 420; height: 54; radius: 27; color: "transparent"; border.color: plane.line; border.width: 2
        Repeater {
            model: me.values.length
            Rectangle {
                property bool used: me.values[index] === me.now
                x: index * 420 / me.values.length; width: 420 / me.values.length; height: 54; radius: 27
                color: used ? plane.chosen : area.pressed ? plane.raised : "transparent"
                Text { anchors.centerIn: parent; text: me.texts[index]; color: parent.used ? plane.overChosen : plane.soft; font.pixelSize: 22 }
                MouseArea { id: area; anchors.fill: parent; onClicked: { if (me.own) me.picked(me.values[index]); else plane.command(me.what, me.values[index]); } }
            }
        }
    }
    Rectangle {
        visible: me.flip
        anchors { right: parent.right; rightMargin: 24; verticalCenter: parent.verticalCenter }
        width: 88; height: 50; radius: 25; color: me.now ? plane.primary : plane.raised; border.color: plane.soft; border.width: me.now ? 0 : 2
        Rectangle {
            x: me.now ? parent.width - width - 6 : 10; anchors.verticalCenter: parent.verticalCenter
            width: me.now ? 38 : 28; height: width; radius: width / 2; color: me.now ? plane.overPrimary : plane.soft
            Behavior on x { NumberAnimation { duration: 120 } }
        }
    }
    MouseArea { objectName: "flip" + me.what; visible: me.flip; anchors.fill: parent; onClicked: plane.command(me.what, me.now ? 0 : 1) }
}
