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
            title: "NXP Freedom FRDM-K66F (High-Speed Flash Pipeline Lab)"
            architecture: "ARM Cortex-M4F @ 180MHz | 2048 KB Dual-Bank Flash | 256 KB SRAM | USB 480Mbps"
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

            // 2.1 RGB LED Card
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

                    Text { text: "RGB LED (PTA11 / PTA10 / PTA8)"; font.pixelSize: 10; font.bold: true; color: "#89b4fa" }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8

                        Column {
                            spacing: 2
                            Rectangle { width: 36; height: 36; radius: 18; color: backend.ledRed ? "#f38ba8" : "#313244"; border.color: "#f38ba8"; border.width: 1 }
                            Text { text: "RED"; font.pixelSize: 8; font.bold: true; color: "#f38ba8"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                        Column {
                            spacing: 2
                            Rectangle { width: 36; height: 36; radius: 18; color: backend.ledGreen ? "#a6e3a1" : "#313244"; border.color: "#a6e3a1"; border.width: 1 }
                            Text { text: "GREEN"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                        Column {
                            spacing: 2
                            Rectangle { width: 36; height: 36; radius: 18; color: backend.ledBlue ? "#89b4fa" : "#313244"; border.color: "#89b4fa"; border.width: 1 }
                            Text { text: "BLUE"; font.pixelSize: 8; font.bold: true; color: "#89b4fa"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                        Column {
                            spacing: 2
                            Rectangle {
                                width: 36; height: 36; radius: 18
                                color: Qt.rgba((backend.ledRed ? 255 : 30)/255.0, (backend.ledGreen ? 255 : 30)/255.0, (backend.ledBlue ? 255 : 30)/255.0, 1.0)
                                border.color: "#cdd6f4"; border.width: 1
                            }
                            Text { text: "BLEND"; font.pixelSize: 8; font.bold: true; color: "#cdd6f4"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 6
                        Rectangle {
                            width: 65; height: 22; radius: 3; color: "#f38ba8"
                            Text { anchors.centerIn: parent; text: "Red [1]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("1\n") }
                        }
                        Rectangle {
                            width: 65; height: 22; radius: 3; color: "#a6e3a1"
                            Text { anchors.centerIn: parent; text: "Green [2]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("2\n") }
                        }
                        Rectangle {
                            width: 65; height: 22; radius: 3; color: "#89b4fa"
                            Text { anchors.centerIn: parent; text: "Blue [3]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("3\n") }
                        }
                    }
                }
            }

            // 2.2 Tactile Buttons Card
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

                    Text { text: "Push-Buttons (SW2 PTD11 / SW3 PTA10)"; font.pixelSize: 10; font.bold: true; color: "#a6e3a1" }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 10

                        Rectangle {
                            width: 110; height: 44; radius: 4; color: "#313244"; border.color: "#a6e3a1"; border.width: 1
                            Column {
                                anchors.centerIn: parent
                                Text { text: "🔘 PRESS SW2"; font.pixelSize: 9; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                                Text { text: "PTD11 (Active-Low)"; font.pixelSize: 8; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onPressed: backend.pressButton("SW2")
                                onReleased: backend.releaseButton("SW2")
                            }
                        }

                        Rectangle {
                            width: 110; height: 44; radius: 4; color: "#313244"; border.color: "#fab387"; border.width: 1
                            Column {
                                anchors.centerIn: parent
                                Text { text: "🔘 PRESS SW3"; font.pixelSize: 9; font.bold: true; color: "#fab387"; anchors.horizontalCenter: parent.horizontalCenter }
                                Text { text: "PTA10 (Active-Low)"; font.pixelSize: 8; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onPressed: backend.pressButton("SW3")
                                onReleased: backend.releaseButton("SW3")
                            }
                        }
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "SW2: " + (backend.btnSw2 ? "Pressed" : "Released") + " | SW3: " + (backend.btnSw3 ? "Pressed" : "Released")
                        font.pixelSize: 9
                        font.family: "Monospace"
                        color: "#bac2de"
                    }
                }
            }

            // 2.3 FTM0 PWM Scope
            OscilloscopeView {
                width: parent.width - 540
                height: parent.height - 16
                title: "FTM0 Channel 0 (180MHz Counter @ 0x40038000)"
                mode: "pwm"
                dutyPct: backend.pwmDuty
                deadTimeNs: 350.0
            }
        }

        // 3. Silicon Capabilities Showcase
        Rectangle {
            width: parent.width - 30
            height: 115
            anchors.horizontalCenter: parent.horizontalCenter
            color: "#1e1e2e"
            border.color: "#fab387"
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
                        text: "K66F High-Speed Flash Pipeline Showcase (Dual-Bank, QuadSPI XIP, eDMA 32-ch)"
                        font.pixelSize: 11
                        font.bold: true
                        color: "#fab387"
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
                        width: 120; height: 26; radius: 3; color: "#fab387"
                        Text { anchors.centerIn: parent; text: "⚡ QuadSPI XIP [q]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("q\n") }
                    }
                    Rectangle {
                        width: 130; height: 26; radius: 3; color: "#89b4fa"
                        Text { anchors.centerIn: parent; text: "🔄 eDMA 32ch Link [d]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("d\n") }
                    }
                    Rectangle {
                        width: 120; height: 26; radius: 3; color: "#a6e3a1"
                        Text { anchors.centerIn: parent; text: "📦 QSPI 64B FIFO [w]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("w\n") }
                    }
                    Rectangle {
                        width: 110; height: 26; radius: 3; color: "#f9e2af"
                        Text { anchors.centerIn: parent; text: "🎛️ DAC0 12-bit [a]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("a\n") }
                    }
                    Rectangle {
                        width: 115; height: 26; radius: 3; color: "#cba6f7"
                        Text { anchors.centerIn: parent; text: "⚙️ FTM0 Motor [m]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("m\n") }
                    }
                    Rectangle {
                        width: 120; height: 26; radius: 3; color: "#94e2d5"
                        Text { anchors.centerIn: parent; text: "🛡️ MPU & USB-HS [k]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("k\n") }
                    }
                    Rectangle {
                        width: 125; height: 26; radius: 3; color: "#f5c2e7"
                        Text { anchors.centerIn: parent; text: "🚀 Dual-Bank M4F [v]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("v\n") }
                    }
                }

                // Badges
                Row {
                    width: parent.width
                    height: 26
                    spacing: 8

                    SiliconBadge { text: "QSPI XIP: " + backend.statusQspi; status: backend.statusQspi }
                    SiliconBadge { text: "eDMA 32ch: " + backend.statusEdma; status: backend.statusEdma }
                    SiliconBadge { text: "FIFOs: " + backend.statusFifo; status: backend.statusFifo }
                    SiliconBadge { text: "DAC0: " + backend.statusDac; status: backend.statusDac }
                    SiliconBadge { text: "FTM0: " + backend.statusMotor; status: backend.statusMotor }
                    SiliconBadge { text: "MPU: " + backend.statusMpu; status: backend.statusMpu }
                    SiliconBadge { text: "Dual-Bank: " + backend.statusArch; status: backend.statusArch }
                }
            }
        }

        Item { height: 8; width: 1 }

        // 4. High-Speed Pipeline & Channel Linking Visualizer
        Rectangle {
            width: parent.width - 30
            height: 165
            anchors.horizontalCenter: parent.horizontalCenter
            color: "#1e1e2e"
            border.color: "#89b4fa"
            border.width: 1
            radius: 6

            Column {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                Item {
                    width: parent.width
                    height: 20
                    Text { anchors.left: parent.left; text: "⚡ High-Speed Bus Pipeline & eDMA Channel Linking Architecture"; font.pixelSize: 11; font.bold: true; color: "#89b4fa" }
                    Text { anchors.right: parent.right; text: "USB High-Speed: 480 Mbps | QuadSPI: 80 MHz DDR"; font.pixelSize: 10; font.family: "Monospace"; color: "#a6e3a1" }
                }

                Row {
                    width: parent.width
                    height: 85
                    spacing: 8

                    // QuadSPI XIP Gauge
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
                            Text { text: "QuadSPI Serial Flash XIP"; font.pixelSize: 10; font.bold: true; color: "#fab387"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Base: 0x68000000 (32 MB)"; font.pixelSize: 9; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Signature: K66_QSPI_XIP_ACTIVE"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Look-Up Table (LUT) HW Decoded"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }

                    // eDMA 32-ch Channel Linking Graph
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
                            Text { text: "eDMA Channel Linking Flow"; font.pixelSize: 10; font.bold: true; color: "#89b4fa"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "CH0 (Major Loop) -> Link CH1"; font.pixelSize: 9; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "32 Autonomous Channels Active"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Zero CPU Intervention Burst"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }

                    // USB High-Speed PHY
                    Rectangle {
                        width: (parent.width - 24) / 3
                        height: parent.height
                        color: "#181825"
                        border.color: "#94e2d5"
                        border.width: 1
                        radius: 4

                        Column {
                            anchors.centerIn: parent
                            spacing: 4
                            Text { text: "USB High-Speed On-Chip PHY"; font.pixelSize: 10; font.bold: true; color: "#94e2d5"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "480 Mbps Transceiver Enabled"; font.pixelSize: 9; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Dedicated Dedicated PLL & Clock"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "ULPI Protocol Emulated"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                    }
                }

                Rectangle {
                    width: parent.width
                    height: 24
                    radius: 3
                    color: "#2689b4fa"
                    border.color: "#89b4fa"
                    border.width: 1

                    Text {
                        anchors.centerIn: parent
                        text: "🚀 PIPELINE STATUS: Dual-Bank 2MB Flash active. Concurrent read-while-write (RWW) operational."
                        font.pixelSize: 10
                        font.bold: true
                        color: "#89b4fa"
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
            title: "Interactive UART0 Serial Console (115200 8N1 @ 0x4006A000)"

            onSendCommand: function(cmd) { backend.sendCommand(cmd + "\n") }
            onClearLogs: function() { backend.clearLogs() }

            Component.onCompleted: {
                backend.logReceived.connect(terminal.appendLog)
            }
        }
    }
}
