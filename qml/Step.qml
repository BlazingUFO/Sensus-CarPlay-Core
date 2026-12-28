import QtQuick 2.0

// a card with a whole number set between lo and hi by - and +, `by` at a time. It is told the new value at once. zero: what stands for 0
Card {
    id: me
    property string name: ""
    property string hint: ""
    property int now: 0
    property int lo: 1
    property int hi: 12
    property int by: 1
    property string zero: ""
    signal picked(int value)
    Column {
        anchors { left: parent.left; leftMargin: 24; right: steps.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
        spacing: 2
        Text { width: parent.width; elide: Text.ElideRight; text: me.name; color: plane.ink; font.pixelSize: 27 }
        Text { width: parent.width; wrapMode: Text.WordWrap; text: me.hint; color: plane.soft; font.pixelSize: 21; visible: me.hint !== "" }
    }
    Row {
        id: steps
        anchors { right: parent.right; rightMargin: 20; verticalCenter: parent.verticalCenter }
        spacing: 14
        Rectangle {
            width: 60; height: 60; radius: 30; color: plane.back
            Rectangle { anchors.fill: parent; radius: 30; color: plane.overTonal; opacity: down.pressed ? 0.14 : 0 }
            Text { anchors.centerIn: parent; text: me.by > 1 ? "\u2212" + me.by : "\u2212"; color: me.now > me.lo ? plane.ink : plane.line; font.pixelSize: me.by > 1 ? 22 : 34 }
            MouseArea { id: down; anchors.fill: parent; onClicked: if (me.now > me.lo) me.picked(Math.max(me.lo, me.now - me.by)) }
        }
        Rectangle {                                    // one at a time, where the large steps do not reach the number
            visible: me.by > 1; width: 60; height: 60; radius: 30; color: plane.back
            Rectangle { anchors.fill: parent; radius: 30; color: plane.overTonal; opacity: down1.pressed ? 0.14 : 0 }
            Text { anchors.centerIn: parent; text: "\u22121"; color: me.now > me.lo ? plane.ink : plane.line; font.pixelSize: 22 }
            MouseArea { id: down1; anchors.fill: parent; onClicked: if (me.now > me.lo) me.picked(me.now - 1) }
        }
        Text { width: me.hi > 99 ? 110 : 40; height: 60; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; text: me.now === 0 && me.zero !== "" ? me.zero : me.now; color: plane.ink; font.pixelSize: 30 }
        Rectangle {
            visible: me.by > 1; width: 60; height: 60; radius: 30; color: plane.back
            Rectangle { anchors.fill: parent; radius: 30; color: plane.overTonal; opacity: up1.pressed ? 0.14 : 0 }
            Text { anchors.centerIn: parent; text: "+1"; color: me.now < me.hi ? plane.ink : plane.line; font.pixelSize: 22 }
            MouseArea { id: up1; anchors.fill: parent; onClicked: if (me.now < me.hi) me.picked(me.now + 1) }
        }
        Rectangle {
            width: 60; height: 60; radius: 30; color: plane.back
            Rectangle { anchors.fill: parent; radius: 30; color: plane.overTonal; opacity: up.pressed ? 0.14 : 0 }
            Text { anchors.centerIn: parent; text: me.by > 1 ? "+" + me.by : "+"; color: me.now < me.hi ? plane.ink : plane.line; font.pixelSize: me.by > 1 ? 22 : 32 }
            MouseArea { id: up; anchors.fill: parent; onClicked: if (me.now < me.hi) me.picked(Math.min(me.hi, me.now + me.by)) }
        }
    }
}
