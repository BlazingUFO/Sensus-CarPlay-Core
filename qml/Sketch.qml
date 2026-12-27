import QtQuick 2.0

// the driver display in small, as it is set: between the gauges the map, the next turn and the song
Item {
    id: me
    property bool turn: plane.nextTurn > 0
    property bool song: plane.mapSong === 1
    property bool under: plane.turnBelow === 1           // the turn
    property bool low: song || (under && turn)
    property bool half: turn && under && song            // both side by side
    width: 248; height: 186
    clip: true
    Rectangle { anchors.fill: parent; radius: 12; color: "#06080e" }
    Rectangle {                                    // the map with its way
        y: 8; width: parent.width; height: me.low ? 100 : 170; color: "#33413a"; clip: true
        Rectangle { x: 118; y: -20; width: 12; height: 220; color: "#5b8def" }
        Rectangle { x: 118; y: 34; width: 160; height: 12; color: "#46564e" }
        Rectangle { x: 115; y: me.low ? 66 : 118; width: 18; height: 18; radius: 9; color: "white"; border.color: "#5b8def"; border.width: 4 }
    }
    Repeater { model: 2; Rectangle { x: index ? 206 : -108; y: 18; width: 150; height: 150; radius: 75; color: "#0c0e14"; border.color: plane.soft; border.width: 2 } }
    Rectangle {
        visible: me.turn; x: 50; y: me.under ? 114 : me.low ? 26 : 40; width: me.half ? 71 : 148; height: me.under ? 50 : 32; radius: 6; color: plane.mapBack ? "#1a2444" : me.under ? "transparent" : "#b00a0c12"
        Image { x: 5; anchors.verticalCenter: parent.verticalCenter; width: 24; height: 24; sourceSize.width: 24; sourceSize.height: 24; source: "icons/sign2.png" }
        Rectangle { x: 34; y: parent.height / 2 - 9; width: 32; height: 7; radius: 3; color: "white" }
        Rectangle { x: 34; y: parent.height / 2 + 3; width: parent.width > 100 ? 80 : 32; height: 5; radius: 2; color: plane.soft }
    }
    Rectangle {
        visible: me.song; x: me.half ? 127 : 50; y: 114; width: me.half ? 71 : 148; height: 50; radius: 6; color: plane.mapBack ? "#1a2444" : "transparent"
        Rectangle { x: 6; y: 14; width: 22; height: 22; radius: 3; color: "#c06a4a" }      // its cover
        Rectangle { x: 33; y: 16; width: me.half ? 32 : 54; height: 7; radius: 3; color: "white" }
        Rectangle { x: 33; y: 28; width: me.half ? 24 : 38; height: 5; radius: 2; color: plane.soft }
    }
}
