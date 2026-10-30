import QtQuick 2.15
import QtQuick.Controls 2.15

Rectangle {
    id: root
    height: 140
    color: "#11111b"
    border.color: "#313244"
    border.width: 1
    radius: 6

    property string mode: "pwm" // "pwm", "dual_dac", "three_phase"
    property real dutyPct: 50.0
    property real deadTimeNs: 500.0
    property string title: "Virtual Hardware Oscilloscope"
    property string channelA: "CH0"
    property string channelB: "CH1"
    property real timeOffset: 0.0

    Timer {
        interval: 33 // ~30 fps
        running: true
        repeat: true
        onTriggered: {
            root.timeOffset += 0.05
            if (root.timeOffset > 1000) root.timeOffset = 0
            scopeCanvas.requestPaint()
        }
    }

    Item {
        id: headerRow
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 8
        height: 20

        Text {
            anchors.left: parent.left
            text: root.title
            font.pixelSize: 11
            font.bold: true
            color: "#f9e2af"
        }

        Text {
            anchors.right: parent.right
            text: root.mode === "pwm" ? ("Duty: " + root.dutyPct.toFixed(1) + "% | Dead-Time: " + root.deadTimeNs + "ns") :
                  root.mode === "three_phase" ? "3-Phase 120° Balanced PWM (U, V, W)" : "Dual 12-bit DAC (2 MSPS)"
            font.pixelSize: 10
            font.family: "Monospace"
            color: "#cdd6f4"
        }
    }

    Canvas {
        id: scopeCanvas
        anchors.top: headerRow.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 6

        onPaint: {
            var ctx = getContext("2d")
            var w = width
            var h = height

            ctx.clearRect(0, 0, w, h)

            // Draw Background Grid
            ctx.strokeStyle = "#181825"
            ctx.lineWidth = 1
            for (var x = 0; x < w; x += 20) {
                ctx.beginPath()
                ctx.moveTo(x, 0)
                ctx.lineTo(x, h)
                ctx.stroke()
            }
            for (var y = 0; y < h; y += 15) {
                ctx.beginPath()
                ctx.moveTo(0, y)
                ctx.lineTo(w, y)
                ctx.stroke()
            }

            // Draw waveforms according to mode
            if (root.mode === "pwm") {
                // Channel 0 (Main)
                ctx.strokeStyle = "#f9e2af"
                ctx.lineWidth = 2
                ctx.beginPath()

                var period = 80.0
                var highW = (root.dutyPct / 100.0) * period
                var yLow = h * 0.42
                var yHigh = h * 0.12

                var curX = 10.0
                ctx.moveTo(curX, yLow)
                while (curX < w) {
                    ctx.lineTo(curX, yHigh)
                    ctx.lineTo(curX + highW, yHigh)
                    ctx.lineTo(curX + highW, yLow)
                    ctx.lineTo(curX + period, yLow)
                    curX += period
                }
                ctx.stroke()

                // Channel 1 (Complementary with Dead-Time)
                ctx.strokeStyle = "#89b4fa"
                ctx.lineWidth = 2
                ctx.beginPath()

                var dtOffset = (root.deadTimeNs / 2000.0) * (period - highW)
                var yCompLow = h * 0.88
                var yCompHigh = h * 0.58

                curX = 10.0 + highW + dtOffset
                ctx.moveTo(10.0, yCompLow)
                while (curX < w) {
                    ctx.lineTo(curX, yCompLow)
                    ctx.lineTo(curX, yCompHigh)
                    var compHighW = period - highW - (dtOffset * 2)
                    if (compHighW < 2) compHighW = 2
                    ctx.lineTo(curX + compHighW, yCompHigh)
                    ctx.lineTo(curX + compHighW, yCompLow)
                    curX += period
                }
                ctx.stroke()

                // Highlight Dead-Time Zone
                ctx.fillStyle = "#4cf38ba8"
                curX = 10.0 + highW
                while (curX < w) {
                    ctx.fillRect(curX, yHigh, dtOffset, yCompLow - yHigh)
                    curX += period
                }
            } else if (root.mode === "three_phase") {
                // 3-Phase Sinusoidal / Modulated
                var colors = ["#f38ba8", "#a6e3a1", "#89b4fa"]
                for (var ph = 0; ph < 3; ph++) {
                    ctx.strokeStyle = colors[ph]
                    ctx.lineWidth = 2
                    ctx.beginPath()
                    var phaseShift = (ph * 2.0 * Math.PI) / 3.0
                    for (var px = 0; px < w; px += 2) {
                        var angle = (px / 30.0) + root.timeOffset + phaseShift
                        var py = (h / 2.0) + Math.sin(angle) * (h * 0.38)
                        if (px === 0) ctx.moveTo(px, py)
                        else ctx.lineTo(px, py)
                    }
                    ctx.stroke()
                }
            } else if (root.mode === "dual_dac") {
                // DAC0 Sine, DAC1 Triangle / Sawtooth
                ctx.strokeStyle = "#a6e3a1" // DAC0
                ctx.lineWidth = 2
                ctx.beginPath()
                for (var sx = 0; sx < w; sx += 2) {
                    var sAng = (sx / 40.0) + root.timeOffset
                    var sy = (h * 0.35) + Math.sin(sAng) * (h * 0.22)
                    if (sx === 0) ctx.moveTo(sx, sy)
                    else ctx.lineTo(sx, sy)
                }
                ctx.stroke()

                ctx.strokeStyle = "#fab387" // DAC1
                ctx.lineWidth = 2
                ctx.beginPath()
                for (var tx = 0; tx < w; tx += 2) {
                    var tPhase = ((tx / 60.0) + root.timeOffset) % 1.0
                    var ty = (h * 0.85) - (tPhase * (h * 0.38))
                    if (tx === 0) ctx.moveTo(tx, ty)
                    else ctx.lineTo(tx, ty)
                }
                ctx.stroke()
            }
        }
    }
}
