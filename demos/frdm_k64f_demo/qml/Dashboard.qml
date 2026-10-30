import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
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
            title: "NXP Freedom FRDM-K64F (Silicon Capabilities Lab)"
            architecture: "ARM Cortex-M4F @ 120MHz | 1024 KB Flash | 256 KB SRAM"
            activeEngine: backend.currentEngine
            running: backend.isEngineRunning

            onSwitchEngine: function(eng) {
                backend.switchEngine(eng)
            }
            onCaptureSnapshot: function() {
                backend.captureSnapshot()
            }
        }

        // 2. Hardware Instrumentation Panel
        Row {
            width: parent.width - 30
            height: 155
            anchors.horizontalCenter: parent.horizontalCenter
            topPadding: 10
            bottomPadding: 6
            spacing: 10

            // 2.1 RGB LED Card with Additive Blending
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

                    Text { text: "RGB LED (PTB22 / PTE26 / PTB21)"; font.pixelSize: 10; font.bold: true; color: "#89b4fa" }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8

                        // Red
                        Column {
                            spacing: 2
                            Rectangle { width: 36; height: 36; radius: 18; color: backend.ledRed ? "#f38ba8" : "#313244"; border.color: "#f38ba8"; border.width: 1 }
                            Text { text: "RED"; font.pixelSize: 8; font.bold: true; color: "#f38ba8"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                        // Green
                        Column {
                            spacing: 2
                            Rectangle { width: 36; height: 36; radius: 18; color: backend.ledGreen ? "#a6e3a1" : "#313244"; border.color: "#a6e3a1"; border.width: 1 }
                            Text { text: "GREEN"; font.pixelSize: 8; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                        // Blue
                        Column {
                            spacing: 2
                            Rectangle { width: 36; height: 36; radius: 18; color: backend.ledBlue ? "#89b4fa" : "#313244"; border.color: "#89b4fa"; border.width: 1 }
                            Text { text: "BLUE"; font.pixelSize: 8; font.bold: true; color: "#89b4fa"; anchors.horizontalCenter: parent.horizontalCenter }
                        }
                        // Blended
                        Column {
                            spacing: 2
                            Rectangle {
                                width: 36; height: 36; radius: 18
                                color: {
                                    var r = backend.ledRed ? 255 : 30
                                    var g = backend.ledGreen ? 255 : 30
                                    var b = backend.ledBlue ? 255 : 30
                                    return Qt.rgba(r/255.0, g/255.0, b/255.0, 1.0)
                                }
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

                    Text { text: "Tactile Push-Buttons (SW2 / SW3)"; font.pixelSize: 10; font.bold: true; color: "#a6e3a1" }

                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 10

                        Rectangle {
                            width: 110; height: 44; radius: 4; color: "#313244"; border.color: "#a6e3a1"; border.width: 1
                            Column {
                                anchors.centerIn: parent
                                Text { text: "🔘 PRESS SW2"; font.pixelSize: 9; font.bold: true; color: "#a6e3a1"; anchors.horizontalCenter: parent.horizontalCenter }
                                Text { text: "PTC6 (Pull-up)"; font.pixelSize: 8; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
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
                                Text { text: "PTA4 / NMI"; font.pixelSize: 8; color: "#a6adc8"; anchors.horizontalCenter: parent.horizontalCenter }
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

            // 2.3 FlexTimer FTM0 Oscilloscope
            OscilloscopeView {
                id: ftmScope
                width: parent.width - 540
                height: parent.height - 16
                title: "FlexTimer FTM0 Complementary Motor PWM (0x40038000)"
                mode: "pwm"
                dutyPct: backend.pwmDuty
                deadTimeNs: 500.0
            }
        }

        // 3. Silicon Capabilities Showcase
        Rectangle {
            width: parent.width - 30
            height: 115
            anchors.horizontalCenter: parent.horizontalCenter
            color: "#1e1e2e"
            border.color: "#f5c2e7"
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
                        text: "Silicon-Specific Hardware Capabilities Showcase (Verified Bare-Metal)"
                        font.pixelSize: 11
                        font.bold: true
                        color: "#f5c2e7"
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

                // Interactive Buttons
                Row {
                    width: parent.width
                    height: 28
                    spacing: 6

                    Rectangle {
                        width: 105; height: 26; radius: 3; color: "#cba6f7"
                        Text { anchors.centerIn: parent; text: "🛡️ MPU [k]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("k\n") }
                    }
                    Rectangle {
                        width: 110; height: 26; radius: 3; color: "#89b4fa"
                        Text { anchors.centerIn: parent; text: "🔄 eDMA 16ch [d]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("d\n") }
                    }
                    Rectangle {
                        width: 100; height: 26; radius: 3; color: "#a6e3a1"
                        Text { anchors.centerIn: parent; text: "📦 FIFOs [w]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("w\n") }
                    }
                    Rectangle {
                        width: 115; height: 26; radius: 3; color: "#fab387"
                        Text { anchors.centerIn: parent; text: "🎛️ Dual DAC [a]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("a\n") }
                    }
                    Rectangle {
                        width: 120; height: 26; radius: 3; color: "#f9e2af"
                        Text { anchors.centerIn: parent; text: "⚙️ FTM0 Motor [m]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("m\n") }
                    }
                    Rectangle {
                        width: 105; height: 26; radius: 3; color: "#6c7086"
                        Text { anchors.centerIn: parent; text: "🚫 No QSPI [q]"; font.pixelSize: 9; font.bold: true; color: "#cdd6f4" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("q\n") }
                    }
                    Rectangle {
                        width: 105; height: 26; radius: 3; color: "#94e2d5"
                        Text { anchors.centerIn: parent; text: "⚡ NVIC Core [v]"; font.pixelSize: 9; font.bold: true; color: "#11111b" }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: backend.sendCommand("v\n") }
                    }
                }

                // Status Badges
                Row {
                    width: parent.width
                    height: 26
                    spacing: 8

                    SiliconBadge { text: "MPU: " + backend.statusMpu; status: backend.statusMpu }
                    SiliconBadge { text: "eDMA: " + backend.statusEdma; status: backend.statusEdma }
                    SiliconBadge { text: "FIFOs: " + backend.statusFifo; status: backend.statusFifo }
                    SiliconBadge { text: "DAC0/1: " + backend.statusDac; status: backend.statusDac }
                    SiliconBadge { text: "FTM0: " + backend.statusMotor; status: backend.statusMotor }
                    SiliconBadge { text: "QSPI: NOT_PRESENT"; status: "NOT_PRESENT" }
                    SiliconBadge { text: "NVIC: " + backend.statusArch; status: backend.statusArch }
                }
            }
        }

        Item { height: 8; width: 1 }

        // 4. MPU 12-Region Heatmap
        MemoryHeatmap {
            id: mpuMap
            width: parent.width - 30
            height: 165
            anchors.horizontalCenter: parent.horizontalCenter
            violationActive: backend.mpuViolationActive

            onInjectViolation: function() {
                backend.sendCommand("k\n")
            }
            onClearViolation: function() {
                backend.clearMpuViolation()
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

            onSendCommand: function(cmd) {
                backend.sendCommand(cmd + "\n")
            }
            onClearLogs: function() {
                backend.clearLogs()
            }

            Component.onCompleted: {
                backend.logReceived.connect(terminal.appendLog)
            }
        }
    }
}
