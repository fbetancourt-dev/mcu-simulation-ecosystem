import QtQuick 2.15
import QtQuick.Controls 2.15

Rectangle {
    id: root
    height: 60
    color: "#11111b"

    property string title: "Target MCU Simulation Dashboard"
    property string architecture: "ARM Cortex-M4F @ 120MHz"
    property string activeEngine: "qemu" // "qemu" or "renode"
    property bool running: false

    signal switchEngine(string engine)
    signal captureSnapshot()

    Row {
        anchors.left: parent.left
        anchors.leftMargin: 20
        anchors.verticalCenter: parent.verticalCenter
        spacing: 12

        Rectangle {
            width: 12
            height: 12
            radius: 6
            color: root.running ? "#a6e3a1" : "#f38ba8"
            anchors.verticalCenter: parent.verticalCenter
        }

        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Text {
                text: root.title
                font.pixelSize: 16
                font.bold: true
                color: "#cdd6f4"
            }

            Text {
                text: root.architecture
                font.pixelSize: 11
                color: "#a6adc8"
            }
        }
    }

    Row {
        anchors.right: parent.right
        anchors.rightMargin: 20
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10

        Text {
            text: "Engine:"
            font.pixelSize: 12
            font.bold: true
            color: "#a6adc8"
            anchors.verticalCenter: parent.verticalCenter
        }

        // QEMU 11.1.3 Button
        Rectangle {
            width: 100
            height: 32
            radius: 4
            color: root.activeEngine === "qemu" ? "#89b4fa" : "#1e1e2e"
            border.color: "#89b4fa"
            border.width: 1

            Text {
                anchors.centerIn: parent
                text: "QEMU 11.1.3"
                font.pixelSize: 11
                font.bold: true
                color: root.activeEngine === "qemu" ? "#11111b" : "#89b4fa"
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (root.activeEngine !== "qemu") {
                        root.switchEngine("qemu")
                    }
                }
            }
        }

        // Renode v1.17.0 Button
        Rectangle {
            width: 105
            height: 32
            radius: 4
            color: root.activeEngine === "renode" ? "#a6e3a1" : "#1e1e2e"
            border.color: "#a6e3a1"
            border.width: 1

            Text {
                anchors.centerIn: parent
                text: "Renode v1.17"
                font.pixelSize: 11
                font.bold: true
                color: root.activeEngine === "renode" ? "#11111b" : "#a6e3a1"
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    if (root.activeEngine !== "renode") {
                        root.switchEngine("renode")
                    }
                }
            }
        }

        // Snapshot Button
        Rectangle {
            width: 105
            height: 32
            radius: 4
            color: "#fab387"

            Text {
                anchors.centerIn: parent
                text: "📸 Snapshot"
                font.pixelSize: 11
                font.bold: true
                color: "#11111b"
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.captureSnapshot()
            }
        }
    }
}
