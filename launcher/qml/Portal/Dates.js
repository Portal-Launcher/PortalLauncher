.pragma library

// Dates the way each language writes them: Nov 25, 2024, 25. Nov. 2024 or 2024年11月25日. The words for months and days
// come from the locale; their order, which Qt keeps only for whole dates with every word written out, stands here.
// launcher/ui/shell/DateText.h has the same for what is written in C++.

// day, dayYear: with a short month. weekday: with the day's name and the long month. time: a day in a list, by the minute.
const styles = {
    "en_US": { day: "MMM d", dayYear: "MMM d, yyyy", weekday: "dddd, MMMM d", weekdayYear: "dddd, MMMM d, yyyy", time: "ddd, MMM d, HH:mm", timeYear: "ddd, MMM d, yyyy, HH:mm" },
    "en": { day: "d MMM", dayYear: "d MMM yyyy", weekday: "dddd d MMMM", weekdayYear: "dddd d MMMM yyyy", time: "ddd d MMM, HH:mm", timeYear: "ddd d MMM yyyy, HH:mm" },
    "de": { day: "d. MMM", dayYear: "d. MMM yyyy", weekday: "dddd, d. MMMM", weekdayYear: "dddd, d. MMMM yyyy", time: "ddd, d. MMM, HH:mm", timeYear: "ddd, d. MMM yyyy, HH:mm" },
    "es": { weekday: "dddd, d 'de' MMMM", weekdayYear: "dddd, d 'de' MMMM 'de' yyyy", time: "ddd, d MMM, HH:mm", timeYear: "ddd, d MMM yyyy, HH:mm", monthYear: "MMMM 'de' yyyy" },
    "pt": { day: "d 'de' MMM", dayYear: "d 'de' MMM 'de' yyyy", weekday: "dddd, d 'de' MMMM", weekdayYear: "dddd, d 'de' MMMM 'de' yyyy", time: "ddd, d 'de' MMM, HH:mm", timeYear: "ddd, d 'de' MMM 'de' yyyy, HH:mm", monthYear: "MMMM 'de' yyyy" },
    "ru": { weekday: "dddd, d MMMM", weekdayYear: "dddd, d MMMM yyyy", time: "ddd, d MMM, HH:mm", timeYear: "ddd, d MMM yyyy, HH:mm" },
    "ms": { weekday: "dddd, d MMMM", weekdayYear: "dddd, d MMMM yyyy", time: "ddd, d MMM, HH:mm", timeYear: "ddd, d MMM yyyy, HH:mm" },
    "fil": { day: "MMM d", dayYear: "MMM d, yyyy", weekday: "dddd, MMMM d", weekdayYear: "dddd, MMMM d, yyyy", time: "ddd, MMM d, HH:mm", timeYear: "ddd, MMM d, yyyy, HH:mm" },
    "ja": { day: "M月d日", dayYear: "yyyy年M月d日", weekday: "M月d日dddd", weekdayYear: "yyyy年M月d日dddd", time: "M月d日(ddd) HH:mm", timeYear: "yyyy年M月d日(ddd) HH:mm", month: "M月", monthYear: "yyyy年M月", shortMonth: "M月", shortMonthYear: "yyyy年M月" },
    "zh": { day: "M月d日", dayYear: "yyyy年M月d日", weekday: "M月d日dddd", weekdayYear: "yyyy年M月d日dddd", time: "M月d日 ddd HH:mm", timeYear: "yyyy年M月d日 ddd HH:mm", month: "M月", monthYear: "yyyy年M月", shortMonth: "M月", shortMonthYear: "yyyy年M月" },
    "ko": { day: "M월 d일", dayYear: "yyyy년 M월 d일", weekday: "M월 d일 dddd", weekdayYear: "yyyy년 M월 d일 dddd", time: "M월 d일 (ddd) HH:mm", timeYear: "yyyy년 M월 d일 (ddd) HH:mm", month: "M월", monthYear: "yyyy년 M월", shortMonth: "M월", shortMonthYear: "yyyy년 M월" }
}
const rest = { month: "MMMM", monthYear: "MMMM yyyy", shortMonth: "MMM", shortMonthYear: "MMM yyyy" }

// `when` is a Date or milliseconds.
function say(when, style) {
    const at = Qt.locale().name
    const own = styles[at] || styles[at.split("_")[0]] || {}
    return new Date(when).toLocaleString(Qt.locale(), own[style] || rest[style] || styles.en[style])
}

// A month as a title of its own. In Russian it is another word there than within a date.
function monthTitle(when, year) {
    const text = say(when, year ? "monthYear" : "month")
    const d = new Date(when)
    const within = Qt.locale().monthName(d.getMonth(), 0)
    const alone = Qt.locale().standaloneMonthName(d.getMonth(), 0)
    const said = text.startsWith(within) && alone.length > 0 ? alone + text.slice(within.length) : text
    return said.charAt(0).toUpperCase() + said.slice(1)
}
