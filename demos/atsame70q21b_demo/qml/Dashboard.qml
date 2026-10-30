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
            title: "Microchip ATSAME70Q21B (Cache Coherency & Motor Lab)"
            architecture: "ARM Cortex-M7 @ 300MHz | L1 Cache (16K I + 16K D) | 128KB TCM | 2048KB Flash"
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

            // 2.1 User LED & Pushbutton Card
            Rectangle {
                width: 260
                height: parent.height - 16
                color: "#1e1e2e"
                border.color: "#313244"
                border.width: 1
                radius: 6

                Column {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 6

                    Text { text: "Board Peripherals (LED0 PA23 / SW0 PA11)"; font.pixelSize: 10; font.bold: true; color: "#89b4fa" }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 20

                        // Yellow LED PA23
                        Column {
                            spacing: 4
                            Rectangle {
                                width: 42; height: 42; radius: 21
                                color: backend.ledYellow ? "#f9e2af" : "#313244"
                                border.color: "#f9e2af"; border.width: 2
                                anchors.horizontalCenter: parent.horizontalCenter
                            }
                            Text { text: "LED0 (PA23)"; font.pixelSize: 8; font.bold: true; color: "#f9e2af"; anchors.horizontalCenter: parent.horizontalCenter }
                        }

                        // Pushbutton SW0 PA11
                        Rectangle {
                            width: 120; height: 44; radius: 4; color: "#313244"; border.color: "#fab387"; border.width: 1
                            Column {
                                anchors.centerIn: parent
                                Text { text: "🔘 PRESS SW0"; font.pixelSize: 9; font.bold: true; color: "#fab387"; anchors.horizontalCenter: parent.horizontalCenter }
                                Text { text: "PA11 (Active-Low)"; font.pixelSize: 8; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onPressed: backend.pressButton("SW0")
                                onReleased: backend.releaseButton("SW0")
                            }
                        }
                    }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8
                        Rectangle {
                            width: 80; height: 22; radius: 3; color: "#f9e2af"
                            Text { anchors.centerIn: parent; text: "Toggle [1]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("1\n") }
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "SW0: " + (backend.btnSw0 ? "Pressed" : "Released")
                            font.pixelSize: 9
                            font.family: "Monospace"
                            color: "#bac2de"
                        }
                    }
                }
            }

            // 2.2 PWM0 Complementary Motor Oscilloscope
            OscilloscopeView {
                width: (parent.width - 280) / 2
                height: parent.height - 16
                title: "PWM0 Complementary Inverter (0x40020000)"
                mode: "pwm"
                dutyPct: backend.pwmDuty
                deadTimeNs: 200.0
            }

            // 2.3 Dual 12-bit DACC Stereo Oscilloscope
            OscilloscopeView {
                width: (parent.width - 280) / 2
                height: parent.height - 16
                title: "Dual 12-bit DACC Stereo Packed (2 MSPS)"
                mode: "dual_dac"
                dutyPct: 50.0
            }
        }

        // 3. Silicon Capabilities Showcase
        Rectangle {
            width: parent.width - 30
            height: 115
            anchors.horizontalCenter: parent.horizontalCenter
            color: "#1e1e2e"
            border.color: "#89b4fa"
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
                        text: "SAME70 Cortex-M7 Showcase (L1 Cache, TCM, XDMAC Linked-Lists, Stereo DACC)"
                        font.pixelSize: 11
                        font.bold: true
                        color: "#89b4fa"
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
                        width: 120; height: 26; radius: 3; color: "#89b4fa"
                        Text { anchors.centerIn: parent; text: "⚡ QSPI XIP [q]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("q\n") }
                    }
                    Rectangle {
                        width: 130; height: 26; radius: 3; color: "#fab387"
                        Text { anchors.centerIn: parent; text: "🔄 XDMAC Linked [d]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("d\n") }
                    }
                    Rectangle {
                        width: 125; height: 26; radius: 3; color: "#a6e3a1"
                        Text { anchors.centerIn: parent; text: "📦 MCAN 64-FIFO [w]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("w\n") }
                    }
                    Rectangle {
                        width: 120; height: 26; radius: 3; color: "#f9e2af"
                        Text { anchors.centerIn: parent; text: "🎛️ Dual DACC [a]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("a\n") }
                    }
                    Rectangle {
                        width: 120; height: 26; radius: 3; color: "#cba6f7"
                        Text { anchors.centerIn: parent; text: "⚙️ PWM0 Motor [m]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("m\n") }
                    }
                    Rectangle {
                        width: 125; height: 26; radius: 3; color: "#94e2d5"
                        Text { anchors.centerIn: parent; text: "🧠 Cache & TCM [v]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("v\n") }
                    }
                    Rectangle {
                        width: 120; height: 26; radius: 3; color: "#f5c2e7"
                        Text { anchors.centerIn: parent; text: "🛡️ 16-reg MPU [k]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("k\n") }
                    }
                }

                // Badges
                Row {
                    width: parent.width
                    height: 26
                    spacing: 8

                    SiliconBadge { text: "QSPI XIP: " + backend.statusQspi; status: backend.statusQspi }
                    SiliconBadge { text: "XDMAC: " + backend.statusEdma; status: backend.statusEdma }
                    SiliconBadge { text: "MCAN FIFO: " + backend.statusFifo; status: backend.statusFifo }
                    SiliconBadge { text: "DACC Stereo: " + backend.statusDac; status: backend.statusDac }
                    SiliconBadge { text: "PWM0 Inverter: " + backend.statusMotor; status: backend.statusMotor }
                    SiliconBadge { text: "L1 Cache/TCM: " + backend.statusArch; status: backend.statusArch }
                    SiliconBadge { text: "Cortex-M7 MPU: " + backend.statusMpu; status: backend.statusMpu }
                }
            }
        }

        Item { height: 8; width: 1 }

        // 4. Cache Coherency & XDMAC Scatter-Gather Visualizer
        Rectangle {
            width: parent.width - 30
            height: 165
            anchors.horizontalCenter: parent.horizontalCenter
            color: "#1e1e2e"
            border.color: "#cba6f7"
            border.width: 1
            radius: 6

            Column {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                Item {
                    width: parent.width
                    height: 20
                    Text { anchors.left: parent.left; text: "🧠 Cortex-M7 L1 Cache Coherency, 128KB TCM & XDMAC Scatter-Gather"; font.pixelSize: 11; font.bold: true; color: "#cba6f7" }
                    Text { anchors.right: parent.right; text: "I-Cache: 16KB | D-Cache: 16KB (32B Line) | ITCM: 64KB | DTCM: 64KB"; font.pixelSize: 10; font.family: "Monospace"; color: "#a6e3a1" }
                }

                Row {
                    width: parent.width
                    height: 85
                    spacing: 8

                    // L1 Cache State
                    Rectangle {
                        width: (parent.width - 24) / 3
                        height: parent.height
                        color: "#181825"
                        border.color: "#89b4fa"
                        border.width: 1
                        radius: 4

                        Column {
                            anchors.centerIn: parent
                            spacing: 4
                            Text { text: "L1 Data & Instruction Cache"; font.pixelSize: 10; font.bold: true; color: "#89b4fa"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "4-way Set Associative | Write-Back"; font.pixelSize: 9; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Clean & Invalidate Validated"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Prevents Stale DMA Reads"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }

                    // Tightly Coupled Memory (TCM)
                    Rectangle {
                        width: (parent.width - 24) / 3
                        height: parent.height
                        color: "#181825"
                        border.color: "#a6e3a1"
                        border.width: 1
                        radius: 4

                        Column {
                            anchors.centerIn: parent
                            spacing: 4
                            Text { text: "Tightly Coupled Memory (TCM)"; font.pixelSize: 10; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Base: 0x00000000 (ITCM) / 0x20000000 (DTCM)"; font.pixelSize: 9; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Zero Wait-States @ 300 MHz"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Deterministic Real-Time ISR Execution"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }

                    // XDMAC Linked-Lists Scatter-Gather
                    Rectangle {
                        width: (parent.width - 24) / 3
                        height: parent.height
                        color: "#181825"
                        border.color: "#fab387"
                        border.width: 1
                        radius: 4

                        Column {
                            anchors.centerIn: parent
                            spacing: 4
                            Text { text: "XDMAC 24-ch Scatter-Gather"; font.pixelSize: 10; font.bold: true; color: "#fab387"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Master Transfer Descriptor Chain"; font.pixelSize: 9; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "NDA -> CDA -> CUBC Auto-Fetch"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Peripheral-to-Memory Hardware Pacing"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }
                }

                Rectangle {
                    width: parent.width
                    height: 24
                    radius: 3
                    color: "#26cba6f7"
                    border.color: "#cba6f7"
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "🛡️ COHERENCY GUARANTEE: D-Cache clean & invalidate active before XDMAC transfers. TCM deterministic."
                        font.pixelSize: 10
                        font.bold: true
                        color: "#cba6f7"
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
            title: "Interactive UART0 / USART1 Serial Console (115200 8N1 @ 0x400E0800)"

            onSendCommand: function(cmd) { backend.sendCommand(cmd + "\n") }
            onClearLogs: function() { backend.clearLogs() }

            Component.onCompleted: {
                backend.logReceived.connect(terminal.appendLog)
            }
        }
    }
}
