// A text written where it is shown (a to-do, a list's name, a memo's name or text): Enter or another place keeps it,
// Esc does not. It is made when the writing begins and ends once: the row it is in may be made anew by what is written.
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

TextField {
    /// What it begins with
    required property string initial
    /// All of it is selected then (else the cursor is at its end)
    property bool selectsAll: false
    /// `changed`: `text` is another one and is to be kept
    signal ended(string text, bool changed)
    property bool over: false
    function end(keep) {
        if (over) return
        over = true
        const written = text.trim()
        ended(written, keep && written !== initial)
    }
    text: initial
    font.pixelSize: 14
    topPadding: 6
    bottomPadding: 6
    leftPadding: 6
    selectByMouse: true
    Component.onCompleted: {
        forceActiveFocus()
        if (selectsAll) selectAll()
        else cursorPosition = text.length
    }
    onAccepted: end(true)
    onActiveFocusChanged: if (!activeFocus) end(true)
    Keys.onEscapePressed: end(false)
}
