// xournal-qt: beside the calculator's lists (qt/docs/features/calculator.md): thin, and there as long as there is more to see.
import QtQuick
import QtQuick.Controls

ScrollBar {
    id: bar
    policy: size < 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
    minimumSize: Math.min(0.5, Math.max(0.12, 16 / Math.max(1, height)))
    padding: 1
    implicitWidth: 7
    contentItem: Rectangle { implicitWidth: 5; radius: 2.5; color: bar.pressed ? "#5f6b65" : "#98a59f" }
    background: null
}
