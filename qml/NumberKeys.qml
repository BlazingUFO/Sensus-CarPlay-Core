import QtQuick 2.0

// keys for a size, over the whole page: "2400x700". The unit has no keyboard of its own, so it is drawn here, as the Store draws its one.
Rectangle {
    id: kb
    visible: false
    color: plane.back
    property string text: ""
    property int w: 0                              // what the text says, 0 while it says no size yet
    property int h: 0
    signal accepted(int w, int h)
    function open(w0, h0) { text = w0 > 0 && h0 > 0 ? w0 + "x" + h0 : ""; visible = true }
    function press(k) {
        if (k === "Del") text = text.slice(0, -1)
        else if (k === "Clear") text = ""
        else if (k === "x") { if (text.length > 0 && text.indexOf("x") < 0) text += "x" }
        else if (text.length < 9 && text.split("x").pop().length < 4) text += k
    }
    onTextChanged: {
        var p = text.split("x"), a = p.length === 2 ? parseInt(p[0], 10) : 0, b = p.length === 2 ? parseInt(p[1], 10) : 0
        var ok = a >= 200 && a <= 3840 && b >= 200 && b <= 3840
        w = ok ? a : 0; h = ok ? b : 0
    }
    MouseArea { anchors.fill: parent }             // nothing leaks through to the page behind
    Column {
        x: 24; width: parent.width - 48; spacing: 14
        anchors.verticalCenter: parent.verticalCenter
        Text { text: "Width x height, 200 to 3840 each"; color: plane.soft; font.pixelSize: 24 }
        Rectangle {
            width: parent.width; height: 84; radius: 16; color: plane.card; border.width: 2; border.color: plane.chosen
            Text { x: 20; anchors.verticalCenter: parent.verticalCenter; text: kb.text.replace("x", " \u00d7 ") + "|"; color: plane.ink; font.pixelSize: 34 }
        }
        Repeater {
            model: [["1", "2", "3"], ["4", "5", "6"], ["7", "8", "9"], ["x", "0", "Del"]]
            Row {
                property variant keys: modelData
                spacing: 10
                Repeater {
                    model: parent.keys
                    Rectangle {
                        width: (kb.width - 48 - 20) / 3; height: 84; radius: 16; color: plane.card
                        Rectangle { anchors.fill: parent; radius: 16; color: plane.overTonal; opacity: hit.pressed ? 0.14 : 0 }
                        Text { anchors.centerIn: parent; text: modelData === "x" ? "\u00d7" : modelData; color: plane.ink; font.pixelSize: modelData === "Del" ? 26 : 34 }
                        MouseArea { id: hit; anchors.fill: parent; onClicked: kb.press(modelData) }
                    }
                }
            }
        }
        Row {
            spacing: 12
            Press { width: (kb.width - 48 - 24) / 3; label: "Cancel"; onHit: kb.visible = false }
            Press { width: (kb.width - 48 - 24) / 3; label: "Clear"; onHit: kb.press("Clear") }
            Press { width: (kb.width - 48 - 24) / 3; label: "Save"; strong: true; opacity: kb.w > 0 ? 1 : 0.4; onHit: if (kb.w > 0) { kb.visible = false; kb.accepted(kb.w, kb.h) } }
        }
    }
}
