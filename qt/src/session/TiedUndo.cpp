#include "TiedUndo.h"

#include <memory>
#include <utility>

#include <QPointer>

#include "undo/UndoRedoHandler.h"

#include "DocumentSession.h"

namespace xqt::tiedundo {

namespace {
class Step;

struct Tie final: public Handle {
    bool undo() override;
    struct Side {
        QPointer<DocumentSession> session;
        Step* step = nullptr;  ///< (nullptr: gone from its stack)
        bool undone = false;
    };
    Side sides[2];
    std::function<void(DocumentSession&, bool)> followed;
    bool busy = false;
};

class Step final: public UndoAction {
public:
    Step(std::shared_ptr<Tie> tie, int side, UndoActionPtr inner):
            UndoAction("TiedUndoAction"), tie(std::move(tie)), side(side), inner(std::move(inner)) {
        this->tie->sides[side].step = this;
    }
    ~Step() override { tie->sides[side].step = nullptr; }

    bool undo(Control* control) override {
        const bool ok = inner->undo(control);
        undone = true;
        follow(true);
        return ok;
    }
    bool redo(Control* control) override {
        const bool ok = inner->redo(control);
        undone = false;
        follow(false);
        return ok;
    }
    std::vector<PageRef> getPages() override { return inner->getPages(); }
    std::string getText() override {
        asked = this;
        return inner->getText();
    }

    /// Whether this is the next step to undo (redo) of its document: a stack only tells the name of that step, and
    /// asks the step for it
    bool isNext(UndoRedoHandler& stack, bool toUndo) const {
        asked = nullptr;
        if (toUndo ? stack.canUndo() : stack.canRedo()) {
            (void)(toUndo ? stack.undoDescription() : stack.redoDescription());
        }
        return asked == this;
    }

private:
    void follow(bool toUndo) {
        const auto t = tie;  // (kept while the other document changes)
        t->sides[side].undone = toUndo;
        Tie::Side& other = t->sides[1 - side];
        if (t->busy || !other.step || !other.session || other.undone == toUndo || other.session->isReplaying()) {
            return;
        }
        t->busy = true;
        // (what is being written or selected there is done first: that may be a newer step)
        other.session->clearSelectionEndText();
        UndoRedoHandler& stack = *other.session->getUndoRedoHandler();
        const bool next = other.step && other.step->isNext(stack, toUndo);
        if (next) {
            if (t->followed) {
                t->followed(*other.session, true);
            }
            toUndo ? stack.undo() : stack.redo();
        }
        t->busy = false;
        if (next && t->followed && other.session) {
            t->followed(*other.session, false);
        }
    }

    static inline const Step* asked = nullptr;
    std::shared_ptr<Tie> tie;
    int side;
    UndoActionPtr inner;
};

bool Tie::undo() {
    for (Side& s: sides) {
        if (!s.step || !s.session || s.undone || s.session->isReplaying()) {
            continue;
        }
        UndoRedoHandler& stack = *s.session->getUndoRedoHandler();
        s.session->clearSelectionEndText();
        if (s.step && s.step->isNext(stack, true)) {
            stack.undo();
            return true;
        }
    }
    return false;
}
}  // namespace

std::shared_ptr<Handle> push(DocumentSession& a, UndoActionPtr stepA, DocumentSession& b, UndoActionPtr stepB,
                             std::function<void(DocumentSession&, bool)> followed) {
    auto tie = std::make_shared<Tie>();
    tie->sides[0].session = &a;
    tie->sides[1].session = &b;
    tie->followed = std::move(followed);
    if (stepA) {
        a.getUndoRedoHandler()->addUndoAction(std::make_unique<Step>(tie, 0, std::move(stepA)));
    }
    if (stepB) {
        b.getUndoRedoHandler()->addUndoAction(std::make_unique<Step>(tie, 1, std::move(stepB)));
    }
    return tie;
}

}  // namespace xqt::tiedundo
