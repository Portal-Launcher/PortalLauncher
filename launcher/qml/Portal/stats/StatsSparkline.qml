import QtQuick
import Portal

// The last few weeks of play in a strip a few pixels high: a tick for each day played, taller for
// more, today brightest. Days not played are left out, so a quiet instance shows a quiet strip.
// Drawn in one picture, since a library shows it on every card it has on screen.
Canvas {
    id: spark

    // Seconds a day, oldest first.
    property var values: []
    property color tone: Theme.series[0]
    property real gap: 1

    readonly property real peak: values.reduce((m, s) => Math.max(m, s), 0)
    readonly property bool any: peak >= 60

    implicitHeight: 12
    implicitWidth: values.length * 2
    visible: any
    renderStrategy: Canvas.Cooperative
    Accessible.ignored: true

    onValuesChanged: requestPaint()
    onToneChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        const n = values.length
        if (n === 0 || peak < 60)
            return
        const step = width / n
        const w = Math.max(1, Math.round(step - gap))
        // A faint floor, so a few ticks read as weeks and not as noise.
        ctx.fillStyle = Theme.alpha(tone, 0.22)
        ctx.fillRect(0, height - 1, width, 1)
        for (let i = 0; i < n; i++) {
            const s = values[i] || 0
            if (s < 60)
                continue
            const h = Math.max(2, Math.round(height * Math.sqrt(s / peak)))
            ctx.fillStyle = i === n - 1 ? tone : Theme.alpha(tone, 0.55)
            ctx.fillRect(Math.round(i * step), height - h, w, h)
        }
    }
}
