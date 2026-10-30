import QtQuick 2.15
import QtQuick.Controls 2.15

Rectangle {
    id: root
    property string text: "STATUS"
    property string status: "READY" // READY, PASS, FAIL, NOT_PRESENT, ACTIVE
    property int fontSize: 10

    height: 24
    width: badgeContent.width + 16
    radius: 4

    color: {
        switch (root.status) {
            case "PASS": return "#26a6e3a1" // Translucent green
            case "FAIL": return "#26f38ba8" // Translucent red
            case "NOT_PRESENT": return "#266c7086" // Translucent gray
            case "ACTIVE": return "#2689b4fa" // Translucent blue
            default: return "#26313244"
        }
    }

    border.color: {
        switch (root.status) {
            case "PASS": return "#a6e3a1"
            case "FAIL": return "#f38ba8"
            case "NOT_PRESENT": return "#6c7086"
            case "ACTIVE": return "#89b4fa"
            default: return "#45475a"
        }
    }
    border.width: 1

    Row {
        id: badgeContent
        anchors.centerIn: parent
        spacing: 4

        Rectangle {
            width: 6
            height: 6
            radius: 3
            anchors.verticalCenter: parent.verticalCenter
            color: root.border.color
        }

        Text {
            text: root.text
            font.pixelSize: root.fontSize
            font.bold: true
            font.family: "Monospace"
            color: root.border.color
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
