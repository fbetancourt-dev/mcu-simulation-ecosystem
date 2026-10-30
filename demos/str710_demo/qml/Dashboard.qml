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
            title: "STMicroelectronics STR710RZ (ARM7 Exception & FIFO Lab)"
            architecture: "ARM7TDMI / ARMv4T @ 66MHz | 6 CPSR Modes | Banked FIQ | 256 KB Flash | 64 KB SRAM"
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

            // 2.1 RGB LED & Buttons Card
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

                    Text { text: "IOPORT0 Peripherals (LEDs & SWs)"; font.pixelSize: 10; font.bold: true; color: "#89b4fa" }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8

                        Column {
                            spacing: 2
                            Rectangle { width: 36; height: 36; radius: 18; color: backend.ledRed ? "#f38ba8" : "#313244"; border.color: "#f38ba8"; border.width: 1 }
                            Text { text: "P0.8 (R)"; font.pixelSize: 8; font.bold: true; color: "#f38ba8"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                        Column {
                            spacing: 2
                            Rectangle { width: 36; height: 36; radius: 18; color: backend.ledGreen ? "#a6e3a1" : "#313244"; border.color: "#a6e3a1"; border.width: 1 }
                            Text { text: "P0.9 (G)"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                        Column {
                            spacing: 2
                            Rectangle { width: 36; height: 36; radius: 18; color: backend.ledBlue ? "#89b4fa" : "#313244"; border.color: "#89b4fa"; border.width: 1 }
                            Text { text: "P0.10 (B)"; font.pixelSize: 8; font.bold: true; color: "#89b4fa"; anchors.horizontalCenter: parent.horizontalCenter }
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

                    Text { text: "Pushbuttons (SW0 P0.12 / SW1 P0.13)"; font.pixelSize: 10; font.bold: true; color: "#a6e3a1" }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 10

                        Rectangle {
                            width: 105; height: 44; radius: 4; color: "#313244"; border.color: "#a6e3a1"; border.width: 1
                            Column {
                                anchors.centerIn: parent
                                Text { text: "🔘 PRESS SW0"; font.pixelSize: 9; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                                Text { text: "P0.12 (Active-Low)"; font.pixelSize: 8; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onPressed: backend.pressButton("SW0")
                                onReleased: backend.releaseButton("SW0")
                            }
                        }

                        Rectangle {
                            width: 105; height: 44; radius: 4; color: "#313244"; border.color: "#fab387"; border.width: 1
                            Column {
                                anchors.centerIn: parent
                                Text { text: "🔘 PRESS SW1"; font.pixelSize: 9; font.bold: true; color: "#fab387"; anchors.horizontalCenter: parent.horizontalCenter }
                                Text { text: "P0.13 (Active-Low)"; font.pixelSize: 8; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onPressed: backend.pressButton("SW1")
                                onReleased: backend.releaseButton("SW1")
                            }
                        }
                    }

                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "SW0: " + (backend.btnSw0 ? "Pressed" : "Released") + " | SW1: " + (backend.btnSw1 ? "Pressed" : "Released")
                        font.pixelSize: 9
                        font.family: "Monospace"
                        color: "#bac2de"
                    }
                }
            }

            // 2.3 TIM0 PWM Scope
            OscilloscopeView {
                width: parent.width - 530
                height: parent.height - 16
                title: "TIM0 Dual PWM Scope (0xE0009000)"
                mode: "pwm"
                dutyPct: backend.pwmDuty
                deadTimeNs: 0.0
            }
        }

        // 3. Silicon Capabilities Showcase
        Rectangle {
            width: parent.width - 30
            height: 115
            anchors.horizontalCenter: parent.horizontalCenter
            color: "#1e1e2e"
            border.color: "#cba6f7"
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
                        text: "STR710 ARM7 Exception & FIFO Lab (Banked FIQ, EIC Hardware Vectoring, BSPI 10W FIFO)"
                        font.pixelSize: 11
                        font.bold: true
                        color: "#cba6f7"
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
                        width: 130; height: 26; radius: 3; color: "#cba6f7"
                        Text { anchors.centerIn: parent; text: "⚡ FIQ & EIC IVR [v]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("v\n") }
                    }
                    Rectangle {
                        width: 125; height: 26; radius: 3; color: "#89b4fa"
                        Text { anchors.centerIn: parent; text: "📦 BSPI 10W FIFO [w]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("w\n") }
                    }
                    Rectangle {
                        width: 115; height: 26; radius: 3; color: "#fab387"
                        Text { anchors.centerIn: parent; text: "⚙️ TIM0 Motor [m]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("m\n") }
                    }
                    Rectangle {
                        width: 110; height: 26; radius: 3; color: "#6c7086"
                        Text { anchors.centerIn: parent; text: "🚫 No QSPI [q]"; font.pixelSize: 9; font.bold: true; color: "#cdd6f4" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("q\n") }
                    }
                    Rectangle {
                        width: 105; height: 26; radius: 3; color: "#6c7086"
                        Text { anchors.centerIn: parent; text: "🚫 No DAC [a]"; font.pixelSize: 9; font.bold: true; color: "#cdd6f4" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("a\n") }
                    }
                    Rectangle {
                        width: 105; height: 26; radius: 3; color: "#6c7086"
                        Text { anchors.centerIn: parent; text: "🚫 No MPU [k]"; font.pixelSize: 9; font.bold: true; color: "#cdd6f4" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("k\n") }
                    }
                    Rectangle {
                        width: 110; height: 26; radius: 3; color: "#6c7086"
                        Text { anchors.centerIn: parent; text: "🚫 No Central DMA [d]"; font.pixelSize: 9; font.bold: true; color: "#cdd6f4" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("d\n") }
                    }
                }

                // Badges
                Row {
                    width: parent.width
                    height: 26
                    spacing: 8

                    SiliconBadge { text: "ARM7 FIQ: " + backend.statusArch; status: backend.statusArch }
                    SiliconBadge { text: "BSPI 10W: " + backend.statusFifo; status: backend.statusFifo }
                    SiliconBadge { text: "TIM0: " + backend.statusMotor; status: backend.statusMotor }
                    SiliconBadge { text: "QSPI: NOT_PRESENT"; status: "NOT_PRESENT" }
                    SiliconBadge { text: "DAC: NOT_PRESENT"; status: "NOT_PRESENT" }
                    SiliconBadge { text: "MPU: NOT_PRESENT"; status: "NOT_PRESENT" }
                    SiliconBadge { text: "Central DMA: NOT_PRESENT"; status: "NOT_PRESENT" }
                }
            }
        }

        Item { height: 8; width: 1 }

        // 4. ARM7 CPSR Modes, Banked FIQ Registers & EIC Vectoring Visualizer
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
                    Text { anchors.left: parent.left; text: "⚡ ARM7TDMI CPSR Exception Modes & FIQ Banked Registers (R8_fiq - R14_fiq)"; font.pixelSize: 11; font.bold: true; color: "#cba6f7" }
                    Text { anchors.right: parent.right; text: "EIC Hardware Vectoring: IVR @ 0xFFFFF818 | Zero RAM Stack Push/Pop"; font.pixelSize: 10; font.family: "Monospace"; color: "#a6e3a1" }
                }

                Row {
                    width: parent.width
                    height: 85
                    spacing: 8

                    // CPSR Modes Machine
                    Rectangle {
                        width: (parent.width - 24) * 0.32
                        height: parent.height
                        color: "#181825"
                        border.color: "#89b4fa"
                        border.width: 1
                        radius: 4

                        Column {
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 3
                            Text { text: "ARM7 6 Core Modes (CPSR)"; font.pixelSize: 9; font.bold: true; color: "#89b4fa"; anchors.horizontalCenter: parent.horizontalCenter }
                            Row {
                                spacing: 4
                                anchors.horizontalCenter: parent.horizontalCenter
                                Rectangle { width: 34; height: 18; radius: 2; color: backend.fiqActive ? "#313244" : "#a6e3a1"; Text { anchors.centerIn: parent; text: "USR"; font.pixelSize: 7; font.bold: true; color: "#11111b" } }
                                Rectangle { width: 34; height: 18; radius: 2; color: backend.fiqActive ? "#f38ba8" : "#313244"; Text { anchors.centerIn: parent; text: "FIQ"; font.pixelSize: 7; font.bold: true; color: backend.fiqActive ? "#11111b" : "#cdd6f4" } }
                                Rectangle { width: 34; height: 18; radius: 2; color: "#313244"; Text { anchors.centerIn: parent; text: "IRQ"; font.pixelSize: 7; color: "#a6adc8" } }
                                Rectangle { width: 34; height: 18; radius: 2; color: "#313244"; Text { anchors.centerIn: parent; text: "SVC"; font.pixelSize: 7; color: "#a6adc8" } }
                                Rectangle { width: 34; height: 18; radius: 2; color: "#313244"; Text { anchors.centerIn: parent; text: "ABT"; font.pixelSize: 7; color: "#a6adc8" } }
                                Rectangle { width: 34; height: 18; radius: 2; color: "#313244"; Text { anchors.centerIn: parent; text: "UND"; font.pixelSize: 7; color: "#a6adc8" } }
                            }
                            Text {
                                text: backend.fiqActive ? "ACTIVE: Fast Interrupt Mode (0x11)" : "ACTIVE: Supervisor / User Mode (0x10/0x13)"
                                font.pixelSize: 8; font.family: "Monospace"; color: backend.fiqActive ? "#f38ba8" : "#a6e3a1"
                                anchors.horizontalCenter: parent.horizontalCenter
                            }
                        }
                    }

                    // Banked FIQ Registers
                    Rectangle {
                        width: (parent.width - 24) * 0.40
                        height: parent.height
                        color: "#181825"
                        border.color: backend.fiqActive ? "#f38ba8" : "#cba6f7"
                        border.width: 1
                        radius: 4

                        Column {
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 3
                            Text { text: "Dedicated Shadow Registers (Zero Overhead)"; font.pixelSize: 9; font.bold: true; color: "#cba6f7"; anchors.horizontalCenter: parent.horizontalCenter }
                            Row {
                                spacing: 3
                                anchors.horizontalCenter: parent.horizontalCenter
                                Repeater {
                                    model: ["R8", "R9", "R10", "R11", "R12", "SP", "LR"]
                                    Rectangle {
                                        width: 32; height: 20; radius: 2
                                        color: backend.fiqActive ? "#f38ba8" : "#313244"
                                        Text { anchors.centerIn: parent; text: backend.fiqActive ? (modelData + "_fiq") : modelData; font.pixelSize: 7; font.bold: true; color: backend.fiqActive ? "#11111b" : "#cdd6f4" }
                                    }
                                }
                            }
                            Text {
                                text: backend.fiqActive ? "Shadow registers switched into active bank. No PUSH/POP required." : "Standard user bank active. Zero-latency shadow waiting."
                                font.pixelSize: 8; color: backend.fiqActive ? "#f38ba8" : "#a6adc8"
                                anchors.horizontalCenter: parent.horizontalCenter
                            }
                        }
                    }

                    // BSPI 10-Word Autonomous FIFO
                    Rectangle {
                        width: (parent.width - 24) * 0.28
                        height: parent.height
                        color: "#181825"
                        border.color: "#fab387"
                        border.width: 1
                        radius: 4

                        Column {
                            anchors.centerIn: parent
                            spacing: 3
                            Text { text: "BSPI 10-Word Circular FIFO"; font.pixelSize: 9; font.bold: true; color: "#fab387"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Depth: 10 Words (16-bit)"; font.pixelSize: 8; font.family: "Monospace"; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Hardware Stream Without Central DMA"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                            Text { text: "Autonomous RX/TX Buffering"; font.pixelSize: 8; color: "#6c7086"; anchors.horizontalCenter: parent.horizontalCenter }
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
                        text: "🛡️ ARCHITECTURAL INTEGRITY: Flat ARMv4T space. Honest N/A reporting for QSPI, DAC, MPU & central DMA."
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
            title: "Interactive UART0 Serial Console (115200 8N1 @ 0xC0004000)"

            onSendCommand: function(cmd) { backend.sendCommand(cmd + "\n") }
            onClearLogs: function() { backend.clearLogs() }

            Component.onCompleted: {
                backend.logReceived.connect(terminal.appendLog)
            }
        }
    }
}
