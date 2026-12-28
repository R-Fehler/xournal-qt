// How long a recording is and when it was made, as the memos, the recordings and the pills show it
// (qt/docs/features/audio.md)

/// "4:07", "1:02:33"
function length(ms) {
    const s = Math.max(0, Math.floor(ms / 1000))
    const two = function(n) { return (n < 10 ? "0" : "") + n }
    return s >= 3600 ? Math.floor(s / 3600) + ":" + two(Math.floor(s / 60) % 60) + ":" + two(s % 60)
                     : Math.floor(s / 60) + ":" + two(s % 60)
}
/// "Today, 15:40"
function when(date) {
    const days = Math.round((new Date().setHours(0, 0, 0, 0) - new Date(date).setHours(0, 0, 0, 0)) / 86400000)
    const day = days === 0 ? qsTr("Today") : days === 1 ? qsTr("Yesterday")
              : date.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    return qsTr("%1, %2").arg(day).arg(Qt.formatTime(date, "hh:mm"))
}
