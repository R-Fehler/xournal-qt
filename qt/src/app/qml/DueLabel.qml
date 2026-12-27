// A to-do's due date as a small pill, coloured by how near it is (LibraryTodosModel::dueState)
import QtQuick
import QtQuick.Controls

Label {
    id: due
    font.pixelSize: 12
    leftPadding: 8
    rightPadding: 8
    topPadding: 2
    bottomPadding: 2
    color: state === "overdue" ? "#b3261e" : state === "today" ? "#8a5a00" : "#3c4043"
    background: Rectangle {
        radius: height / 2
        color: due.state === "overdue" ? "#fce8e6" : due.state === "today" ? "#fdf1d0"
             : due.state === "week" ? "#e8f0fe" : "#f1f3f4"
    }
}
