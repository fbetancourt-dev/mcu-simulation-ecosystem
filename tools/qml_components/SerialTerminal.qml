import QtQuick 2.15
import QtQuick.Controls 2.15

Rectangle {
    id: root
    color: "#11111b"
    border.color: "#313244"
    border.width: 1
    radius: 6

    property string title: "Interactive Serial Console (UART)"
    signal sendCommand(string cmd)
    signal clearLogs()

    function appendLog(line) {
        logModel.append({ "msg": line })
        if (logModel.count > 1000) {
            logModel.remove(0, 100)
        }
        listView.positionViewAtEnd()
    }

    function clear() {
        logModel.clear()
    }

    ListModel {
        id: logModel
    }

    Column {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        // Title and actions
        Item {
            width: parent.width
            height: 24

            Text {
                anchors.left: parent.left
                text: root.title
                font.pixelSize: 11
                font.bold: true
                color: "#cdd6f4"
                anchors.verticalCenter: parent.verticalCenter
            }



            Rectangle {
                anchors.right: parent.right
                width: 60
                height: 22
                radius: 3
                color: "#45475a"

                Text {
                    anchors.centerIn: parent
                    text: "Clear"
                    font.pixelSize: 10
                    color: "#cdd6f4"
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.clear()
                        root.clearLogs()
                    }
                }
            }
        }

        // Terminal Output Box
        Rectangle {
            width: parent.width
            height: parent.height - 70
            color: "#181825"
            border.color: "#313244"
            border.width: 1
            radius: 4
            clip: true

            ListView {
                id: listView
                anchors.fill: parent
                anchors.margins: 6
                model: logModel
                delegate: Text {
                    width: listView.width
                    text: model.msg
                    font.family: "Monospace"
                    font.pixelSize: 11
                    wrapMode: Text.WrapAnywhere
                    color: {
                        var m = model.msg
                        if (m.indexOf("[PASS]") !== -1 || m.indexOf("PASSED") !== -1 || m.indexOf("SUCCESS") !== -1) return "#a6e3a1"
                        if (m.indexOf("[FAIL]") !== -1 || m.indexOf("ERROR") !== -1 || m.indexOf("FAULT") !== -1) return "#f38ba8"
                        if (m.indexOf("[NOT_PRESENT]") !== -1 || m.indexOf("N/A") !== -1) return "#6c7086"
                        if (m.indexOf("TX >") !== -1 || m.indexOf("CMD:") !== -1) return "#89b4fa"
                        if (m.indexOf("===") !== -1 || m.indexOf("---") !== -1) return "#f9e2af"
                        return "#bac2de"
                    }
                }
                ScrollBar.vertical: ScrollBar {
                    policy: ScrollBar.AsNeeded
                }
            }
        }

        // TX Entry Bar
        Row {
            width: parent.width
            height: 30
            spacing: 6

            Text {
                text: "TX >"
                font.family: "Monospace"
                font.pixelSize: 12
                font.bold: true
                color: "#89b4fa"
                anchors.verticalCenter: parent.verticalCenter
            }

            Rectangle {
                width: parent.width - 120
                height: 30
                color: "#181825"
                border.color: cmdInput.activeFocus ? "#89b4fa" : "#45475a"
                border.width: 1
                radius: 4

                TextInput {
                    id: cmdInput
                    anchors.fill: parent
                    anchors.margins: 6
                    font.family: "Monospace"
                    font.pixelSize: 11
                    color: "#cdd6f4"
                    selectByMouse: true
                    onAccepted: {
                        if (text.length > 0) {
                            root.sendCommand(text)
                            text = ""
                        }
                    }
                }
            }

            Rectangle {
                width: 70
                height: 30
                radius: 4
                color: "#89b4fa"

                Text {
                    anchors.centerIn: parent
                    text: "Send"
                    font.pixelSize: 11
                    font.bold: true
                    color: "#11111b"
                }

                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (cmdInput.text.length > 0) {
                            root.sendCommand(cmdInput.text)
                            cmdInput.text = ""
                        }
                    }
                }
            }
        }
    }
}
