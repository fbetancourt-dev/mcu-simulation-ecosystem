import QtQuick 2.15
import QtQuick.Controls 2.15

Rectangle {
    id: root
    height: 180
    color: "#1e1e2e"
    border.color: "#313244"
    border.width: 1
    radius: 6

    property string title: "Memory Protection Unit (MPU) & Bus Arbiter Map"
    property bool violationActive: false
    property string violationAddr: "0x20001000"
    property string violationDetail: "User-mode write to privileged SRAM descriptor denied"

    signal injectViolation()
    signal clearViolation()

    Column {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 8

        Item {
            width: parent.width
            height: 22

            Text {
                anchors.left: parent.left
                text: root.title
                font.pixelSize: 11
                font.bold: true
                color: "#cba6f7"
                anchors.verticalCenter: parent.verticalCenter
            }



            Rectangle {
                anchors.right: parent.right
                width: 130
                height: 22
                radius: 4
                color: root.violationActive ? "#a6e3a1" : "#f38ba8"

                Text {
                    anchors.centerIn: parent
                    text: root.violationActive ? "Clear Violation" : "⚠️ Inject Violation"
                    font.pixelSize: 10
                    font.bold: true
                    color: "#11111b"
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (root.violationActive) {
                            root.violationActive = false
                            root.clearViolation()
                        } else {
                            root.violationActive = true
                            root.injectViolation()
                        }
                    }
                }
            }
        }

        // Memory Regions Grid
        Row {
            width: parent.width
            height: 90
            spacing: 6

            // Region 0: Flash Code (0x00000000)
            Rectangle {
                width: (parent.width - 24) / 4
                height: parent.height
                radius: 4
                color: "#181825"
                border.color: "#89b4fa"
                border.width: 1

                Column {
                    anchors.centerIn: parent
                    spacing: 4
                    Text { text: "REGION 0: Flash"; font.pixelSize: 10; font.bold: true; color: "#89b4fa"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "0x00000000"; font.pixelSize: 9; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "1024 KB | R-X"; font.pixelSize: 9; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "Supervisor/User"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                }
            }

            // Region 1: SRAM_L / Stack (0x1FFF0000)
            Rectangle {
                width: (parent.width - 24) / 4
                height: parent.height
                radius: 4
                color: "#181825"
                border.color: "#a6e3a1"
                border.width: 1

                Column {
                    anchors.centerIn: parent
                    spacing: 4
                    Text { text: "REGION 1: SRAM_L"; font.pixelSize: 10; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "0x1FFF0000"; font.pixelSize: 9; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "64 KB | RW-"; font.pixelSize: 9; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "Full Access"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                }
            }

            // Region 2: SRAM_U Protected Kernel / DMA (0x20000000)
            Rectangle {
                id: reg2Card
                width: (parent.width - 24) / 4
                height: parent.height
                radius: 4
                color: root.violationActive ? "#4cf38ba8" : "#181825"
                border.color: root.violationActive ? "#f38ba8" : "#f9e2af"
                border.width: root.violationActive ? 2 : 1

                SequentialAnimation on opacity {
                    running: root.violationActive
                    loops: Animation.Infinite
                    PropertyAnimation { to: 0.5; duration: 400 }
                    PropertyAnimation { to: 1.0; duration: 400 }
                }

                Column {
                    anchors.centerIn: parent
                    spacing: 4
                    Text { text: "REGION 2: Kernel SRAM"; font.pixelSize: 10; font.bold: true; color: root.violationActive ? "#f38ba8" : "#f9e2af"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "0x20000000"; font.pixelSize: 9; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "192 KB | RW-"; font.pixelSize: 9; color: root.violationActive ? "#f38ba8" : "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: root.violationActive ? "VIOLATION DETECTED" : "Privileged Only"; font.pixelSize: 8; font.bold: root.violationActive; color: root.violationActive ? "#f38ba8" : "#fab387"; anchors.horizontalCenter: parent.horizontalCenter }
                }
            }

            // Region 3: Peripherals & System MPU (0x40000000)
            Rectangle {
                width: (parent.width - 24) / 4
                height: parent.height
                radius: 4
                color: "#181825"
                border.color: "#cba6f7"
                border.width: 1

                Column {
                    anchors.centerIn: parent
                    spacing: 4
                    Text { text: "REGION 3: Peripherals"; font.pixelSize: 10; font.bold: true; color: "#cba6f7"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "0x40000000"; font.pixelSize: 9; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "eDMA/UART/FTM"; font.pixelSize: 9; color: "#cba6f7"; anchors.horizontalCenter: parent.horizontalCenter }
                    Text { text: "Supervisor Guarded"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                }
            }
        }

        // Status banner when violation is active
        Rectangle {
            width: parent.width
            height: 24
            radius: 3
            color: root.violationActive ? "#26f38ba8" : "#26a6e3a1"
            border.color: root.violationActive ? "#f38ba8" : "#a6e3a1"
            border.width: 1

            Text {
                anchors.centerIn: parent
                text: root.violationActive ?
                      ("🚨 FAULT: Address " + root.violationAddr + " | " + root.violationDetail + " [CESR.SPERR=1]") :
                      "🛡️ MPU BUS GUARDIAN: All 12 regions active. Multi-master bus arbiters nominal."
                font.pixelSize: 10
                font.bold: true
                color: root.violationActive ? "#f38ba8" : "#a6e3a1"
            }
        }
    }
}
