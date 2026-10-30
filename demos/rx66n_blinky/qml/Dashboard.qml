import QtQuick 2.15
import QtQuick.Controls 2.15
import "../../../tools/qml_components"

Rectangle {
    id: windowRoot
    width: 1120
    height: 860
    color: "#181825"

    property var backend: backendController

    Column {
        anchors.fill: parent
        spacing: 0

        // 1. Silicon Header
        SiliconHeader {
            id: header
            width: parent.width
            title: "Renesas Target Board RX66N (Motor Safety & CISC Core Lab)"
            architecture: "Renesas RXv3 CISC @ 120MHz | 16 HW Register Banks | 2048 KB Flash | 512 KB SRAM"
            activeEngine: backend.currentEngine
            running: backend.isEngineRunning

            onSwitchEngine: function(eng) { backend.switchEngine(eng) }
            onCaptureSnapshot: function() { backend.captureSnapshot() }
        }

        // 2. Hardware Instrumentation Panel
        Row {
            width: parent.width - 30
            height: 155
            anchors.horizontalCenter: parent.horizontalCenter
            topPadding: 10
            bottomPadding: 6
            spacing: 10

            // 2.1 Dual LEDs Card
            Rectangle {
                width: 250
                height: parent.height - 16
                color: "#1e1e2e"
                border.color: "#313244"
                border.width: 1
                radius: 6

                Column {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 6

                    Text { text: "Target Board LEDs (PORT3: P32 / P33)"; font.pixelSize: 10; font.bold: true; color: "#89b4fa" }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 24

                        Column {
                            spacing: 4
                            Rectangle {
                                width: 44; height: 44; radius: 22
                                color: backend.led0 ? "#a6e3a1" : "#313244"
                                border.color: "#a6e3a1"; border.width: 2
                                anchors.horizontalCenter: parent.horizontalCenter
                            }
                            Text { text: "LED0 (P32)"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                        }

                        Column {
                            spacing: 4
                            Rectangle {
                                width: 44; height: 44; radius: 22
                                color: backend.led1 ? "#a6e3a1" : "#313244"
                                border.color: "#a6e3a1"; border.width: 2
                                anchors.horizontalCenter: parent.horizontalCenter
                            }
                            Text { text: "LED1 (P33)"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8
                        Rectangle {
                            width: 80; height: 22; radius: 3; color: "#a6e3a1"
                            Text { anchors.centerIn: parent; text: "Toggle 0 [1]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("1\n") }
                        }
                        Rectangle {
                            width: 80; height: 22; radius: 3; color: "#a6e3a1"
                            Text { anchors.centerIn: parent; text: "Toggle 1 [2]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("2\n") }
                        }
                    }
                }
            }

            // 2.2 MTU3 3-Phase Motor Inverter Oscilloscope
            OscilloscopeView {
                width: parent.width - 500
                height: parent.height - 16
                title: "MTU3 3-Phase Complementary PWM (U, V, W @ 120° Offset)"
                mode: backend.poe3Tripped ? "pwm" : "three_phase"
                dutyPct: backend.poe3Tripped ? 0.0 : 50.0
            }

            // 2.3 POE3 Emergency Stop Control Card
            Rectangle {
                width: 220
                height: parent.height - 16
                color: "#1e1e2e"
                border.color: backend.poe3Tripped ? "#f38ba8" : "#313244"
                border.width: backend.poe3Tripped ? 2 : 1
                radius: 6

                Column {
                    anchors.centerIn: parent
                    spacing: 8

                    Rectangle {
                        width: 130
                        height: 50
                        radius: 6
                        color: backend.poe3Tripped ? "#a6e3a1" : "#f38ba8"
                        border.color: "#11111b"; border.width: 2
                        anchors.horizontalCenter: parent.horizontalCenter

                        Text {
                            anchors.centerIn: parent
                            text: backend.poe3Tripped ? "RESET POE3" : "🚨 EMERGENCY\nSTOP (POE3)"
                            font.pixelSize: 10
                            font.bold: true
                            color: "#11111b"
                            horizontalAlignment: Text.AlignHCenter
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (backend.poe3Tripped) backend.resetPoe3()
                                else backend.tripPoe3()
                            }
                        }
                    }

                    Text {
                        text: backend.poe3Tripped ? "PWM GATES SHUT OFF (SAFE)" : "HW Asynchronous Guard Active"
                        font.pixelSize: 8
                        font.bold: true
                        color: backend.poe3Tripped ? "#f38ba8" : "#a6adc8"
                        anchors.horizontalCenter: parent.horizontalCenter
                    }
                }
            }
        }

        // 3. Silicon Capabilities Showcase
        Rectangle {
            width: parent.width - 30
            height: 115
            anchors.horizontalCenter: parent.horizontalCenter
            color: "#1e1e2e"
            border.color: "#a6e3a1"
            border.width: 1
            radius: 6

            Column {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 6

                Item {
                    width: parent.width
                    height: 22

                    Text {
                        anchors.left: parent.left
                        text: "RX66N Motor Safety & CISC Showcase (Fast IRQ 16-Banks, MTU3+POE3, DMACA+DTC)"
                        font.pixelSize: 11
                        font.bold: true
                        color: "#a6e3a1"
                        anchors.verticalCenter: parent.verticalCenter
                    }

                    Rectangle {
                        anchors.right: parent.right
                        width: 110
                        height: 22
                        radius: 3
                        color: "#cdd6f4"
                        Text { anchors.centerIn: parent; text: "⚡ Run All Tests"; font.pixelSize: 10; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.runAllTests() }
                    }
                }

                // Buttons
                Row {
                    width: parent.width
                    height: 28
                    spacing: 6

                    Rectangle {
                        width: 130; height: 26; radius: 3; color: "#a6e3a1"
                        Text { anchors.centerIn: parent; text: "⚡ Fast IRQ Banks [v]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("v\n") }
                    }
                    Rectangle {
                        width: 125; height: 26; radius: 3; color: "#f9e2af"
                        Text { anchors.centerIn: parent; text: "⚙️ MTU3 3-Phase [m]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("m\n") }
                    }
                    Rectangle {
                        width: 125; height: 26; radius: 3; color: "#89b4fa"
                        Text { anchors.centerIn: parent; text: "🔄 DMACA + DTC [d]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("d\n") }
                    }
                    Rectangle {
                        width: 120; height: 26; radius: 3; color: "#94e2d5"
                        Text { anchors.centerIn: parent; text: "📦 SCI0 16B FIFO [w]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("w\n") }
                    }
                    Rectangle {
                        width: 120; height: 26; radius: 3; color: "#fab387"
                        Text { anchors.centerIn: parent; text: "🎛️ Dual 12-bit D/A [a]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("a\n") }
                    }
                    Rectangle {
                        width: 120; height: 26; radius: 3; color: "#cba6f7"
                        Text { anchors.centerIn: parent; text: "🛡️ RXv3 MPU 8-reg [k]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("k\n") }
                    }
                    Rectangle {
                        width: 110; height: 26; radius: 3; color: "#f5c2e7"
                        Text { anchors.centerIn: parent; text: "⚡ QSPIC XIP [q]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("q\n") }
                    }
                }

                // Badges
                Row {
                    width: parent.width
                    height: 26
                    spacing: 8

                    SiliconBadge { text: "Fast IRQ: " + backend.statusArch; status: backend.statusArch }
                    SiliconBadge { text: "MTU3/POE3: " + backend.statusMotor; status: backend.statusMotor }
                    SiliconBadge { text: "DMACA/DTC: " + backend.statusEdma; status: backend.statusEdma }
                    SiliconBadge { text: "SCI0 FIFO: " + backend.statusFifo; status: backend.statusFifo }
                    SiliconBadge { text: "Dual D/A: " + backend.statusDac; status: backend.statusDac }
                    SiliconBadge { text: "RXv3 MPU: " + backend.statusMpu; status: backend.statusMpu }
                    SiliconBadge { text: "QSPIC: " + backend.statusQspi; status: backend.statusQspi }
                }
            }
        }

        Item { height: 8; width: 1 }

        // 4. Fast IRQ 16-Bank & Motor Safety Visualizer
        Rectangle {
            width: parent.width - 30
            height: 165
            anchors.horizontalCenter: parent.horizontalCenter
            color: "#1e1e2e"
            border.color: "#a6e3a1"
            border.width: 1
            radius: 6

            Column {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                Item {
                    width: parent.width
                    height: 20
                    Text { anchors.left: parent.left; text: "⚡ ICU Fast Interrupt (16 Hardware Save Banks) & MTU3/POE3 Inverter Safety"; font.pixelSize: 11; font.bold: true; color: "#a6e3a1" }
                    Text { anchors.right: parent.right; text: "Context Switch: 1 Cycle (SAVE/RSTR) | Zero Stack Overhead | POE3 HW Interlock"; font.pixelSize: 10; font.family: "Monospace"; color: "#89b4fa" }
                }

                Row {
                    width: parent.width
                    height: 85
                    spacing: 8

                    // Fast IRQ 16-Banks Grid
                    Rectangle {
                        width: (parent.width - 24) * 0.45
                        height: parent.height
                        color: "#181825"
                        border.color: "#a6e3a1"
                        border.width: 1
                        radius: 4

                        Column {
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 4

                            Text { text: "ICU 16 Register Banks (BANK0-BANK15)"; font.pixelSize: 9; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }

                            Grid {
                                columns: 8
                                spacing: 4
                                anchors.horizontalCenter: parent.horizontalCenter

                                Repeater {
                                    model: 16
                                    Rectangle {
                                        width: 24; height: 20; radius: 2
                                        color: index === backend.activeBank ? "#a6e3a1" : "#313244"
                                        Text { anchors.centerIn: parent; text: "B" + index; font.pixelSize: 7; font.bold: true; color: index === backend.activeBank ? "#11111b" : "#cdd6f4" }
                                    }
                                }
                            }

                            Text {
                                text: "Active Bank: BANK " + backend.activeBank + " | Latency: 6 Cycles Deterministic"
                                font.pixelSize: 8
                                font.family: "Monospace"
                                color: "#bac2de"
                                anchors.horizontalCenter: parent.horizontalCenter
                            }
                        }
                    }

                    // MTU3 / POE3 Emergency Interlock
                    Rectangle {
                        width: (parent.width - 24) * 0.30
                        height: parent.height
                        color: "#181825"
                        border.color: backend.poe3Tripped ? "#f38ba8" : "#fab387"
                        border.width: 1
                        radius: 4

                        Column {
                            anchors.centerIn: parent
                            spacing: 4
                            Text { text: "POE3 Hardware Emergency Stop"; font.pixelSize: 9; font.bold: true; color: backend.poe3Tripped ? "#f38ba8" : "#fab387"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: backend.poe3Tripped ? "STATUS: TRIPPED (Hi-Z Outputs)" : "STATUS: NORMAL (Driving Inverter)"; font.pixelSize: 8; font.bold: true; color: backend.poe3Tripped ? "#f38ba8" : "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Asynchronous Pin Trip to MTU3 Gates"; font.pixelSize: 8; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Immediate Motor De-energization"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }

                    // DTC vs DMACA
                    Rectangle {
                        width: (parent.width - 24) * 0.25
                        height: parent.height
                        color: "#181825"
                        border.color: "#89b4fa"
                        border.width: 1
                        radius: 4

                        Column {
                            anchors.centerIn: parent
                            spacing: 4
                            Text { text: "DMACA + DTC Sequencer"; font.pixelSize: 9; font.bold: true; color: "#89b4fa"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "8 DMAC Channels + DTC Engine"; font.pixelSize: 8; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "RAM Vector Descriptor Read"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Background Multi-Transfer"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }
                }

                Rectangle {
                    width: parent.width
                    height: 24
                    radius: 3
                    color: "#26a6e3a1"
                    border.color: "#a6e3a1"
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "🛡️ SAFETY COMPLIANCE: MTU3 Dead-Time active. Fast IRQ Save Banks operational in 1 cycle."
                        font.pixelSize: 10
                        font.bold: true
                        color: "#a6e3a1"
                    }
                }
            }
        }

        Item { height: 8; width: 1 }

        // 5. Interactive UART Serial Console
        SerialTerminal {
            id: terminal
            width: parent.width - 30
            height: 310
            anchors.horizontalCenter: parent.horizontalCenter
            title: "Interactive SCI0 UART Serial Console (115200 8N1 @ 0x0008A000)"

            onSendCommand: function(cmd) { backend.sendCommand(cmd + "\n") }
            onClearLogs: function() { backend.clearLogs() }

            Component.onCompleted: {
                backend.logReceived.connect(terminal.appendLog)
            }
        }
    }
}
