import QtQuick
import Portal

// The last few weeks of play in a strip a few pixels high: a 2 px bar for each day played, taller for
// more, the last seven days in the full tone and the weeks before them lighter. Days not played are
// left out, so a quiet instance shows a quiet strip. Drawn in one picture, since a library shows it
// on every card it has on screen.
Canvas {
    id: spark

    // Seconds a day, oldest first.
    property var values: []
    property color tone: Theme.accent
    property real bar: 2
    property real gap: 1

    readonly property real peak: values.reduce((m, s) => Math.max(m, s), 0)
    readonly property bool any: peak >= 60

    implicitHeight: 14
    implicitWidth: values.length * (bar + gap) - gap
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
        // Right-aligned at the set pitch, so every card draws its days the same size.
        const step = bar + gap
        const left = Math.round(width - (n * step - gap))
        for (let i = 0; i < n; i++) {
            const s = values[i] || 0
            if (s < 60)
                continue
            const h = Math.max(2, Math.round(height * Math.sqrt(s / peak)))
            ctx.fillStyle = i >= n - 7 ? tone : Theme.alpha(tone, 0.35)
            ctx.fillRect(left + i * step, height - h, bar, h)
        }
    }
}
