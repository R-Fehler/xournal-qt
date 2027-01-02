/*
 * xournal-qt: one action that changed two documents (qt/docs/features/collections.md, "Undo"): something was sent to a
 * collection and marked in its source. Each document has its step on its own undo stack; the two know each other.
 *
 * Undoing (redoing) one of them does the same in the other document, if the other step is the next one to undo (redo)
 * there. Where something was done after it, the other document stays as it is: nothing newer is lost for it. A document
 * that was closed meanwhile is left out. UI thread.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <memory>

#include "undo/UndoAction.h"

namespace xqt {

class DocumentSession;

namespace tiedundo {

/// The action as one thing, for a message's Undo
class Handle {
public:
    virtual ~Handle() = default;
    /// Undo it, in both documents where it is the last step of both. False: it is the last step of neither (something
    /// was done since), or it is undone already.
    virtual bool undo() = 0;
};

/// Push both steps, tied, onto their sessions' undo stacks. One may be missing: the action changed only one document.
/// `followed`: told of the other document before (true) and after (false) it is changed along with the one in hand (to
/// save it).
std::shared_ptr<Handle> push(DocumentSession& a, UndoActionPtr stepA, DocumentSession& b, UndoActionPtr stepB,
                             std::function<void(DocumentSession&, bool before)> followed = {});

}  // namespace tiedundo
}  // namespace xqt
