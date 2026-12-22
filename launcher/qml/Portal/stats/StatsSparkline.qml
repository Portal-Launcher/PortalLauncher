import QtQuick
import Portal

// The last few weeks of play in a strip a few pixels high: a 2 px bar for each day played, taller for
// more, the last seven days in the full tone and the weeks before them lighter. A day not played is a
// stub, so the strip reads as days in a row and not as loose marks. Under three days played it says
// nothing and stays away. Drawn in one picture, since a library shows it
// on every card it has on screen.
Canvas {
    id: spark

    // Seconds a day, oldest first.
    property var values: []
    property color tone: Theme.accent
    property real bar: 2
    property real gap: 1

    readonly property real peak: values.reduce((m, s) => Math.max(m, s), 0)
    readonly property bool any: values.reduce((n, s) => n + (s >= 60 ? 1 : 0), 0) >= 3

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
        if (n === 0 || !any)
            return
        // Right-aligned at the set pitch, so every card draws its days the same size.
        const step = bar + gap
        const left = Math.round(width - (n * step - gap))
        for (let i = 0; i < n; i++) {
            const s = values[i] || 0
            const played = s >= 60
            const h = played ? Math.max(4, Math.round(height * Math.sqrt(s / peak))) : 2
            ctx.fillStyle = !played ? Theme.alpha(tone, 0.22) : i >= n - 7 ? tone : Theme.alpha(tone, 0.45)
            ctx.fillRect(left + i * step, height - h, bar, h)
        }
    }
}
