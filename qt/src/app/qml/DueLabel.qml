// A to-do's due date as a small pill: "Today", "Friday", "20.01.27"; coloured by how near it is (its state,
// LibraryTodosModel::dueState)
import QtQuick
import QtQuick.Controls

Label {
    id: label
    /// "YYYY-MM-DD" ("": none)
    property string due: ""
    text: {
        const d = new Date(due + "T00:00:00")
        if (isNaN(d.getTime())) return due
        const today = new Date()
        today.setHours(0, 0, 0, 0)
        const days = Math.round((d.getTime() - today.getTime()) / 86400000)
        if (days === 0) return qsTr("Today")
        if (days === 1) return qsTr("Tomorrow")
        if (days === -1) return qsTr("Yesterday")
        if (days > 1 && days < 7) return d.toLocaleDateString(Qt.locale(), "dddd")
        return d.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }
    font.pixelSize: 12
    leftPadding: 8
    rightPadding: 8
    topPadding: 2
    bottomPadding: 2
    color: state === "overdue" ? "#b3261e" : state === "today" ? "#8a5a00" : "#3c4043"
    background: Rectangle {
        radius: height / 2
        color: label.state === "overdue" ? "#fce8e6" : label.state === "today" ? "#fdf1d0"
             : label.state === "week" ? "#e8f0fe" : "#f1f3f4"
    }
}
