/*
 * xournal-qt: sending to a collection (qt/docs/features/collections.md), the QML object `app.collect`; its button and
 * choices are SendButton.qml and SendMenu.qml, the collection's tab CollectionTab.qml.
 *
 * What is sent comes from a canvas (CanvasView::takeSelectedText, takeMark, takeSelection), from the last snip or
 * copied page, or is a page; what it becomes on the collection's page is session/Collection.h. The source's highlight
 * and the card are one action on two undo stacks (session/TiedUndo.h). The collection is opened behind the document
 * being read if it is not open, in this window or another, and saved after each Send while it has no other changes.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QUrl>

#include "canvas/CanvasView.h"
#include "session/Collection.h"
#include "session/TiedUndo.h"

#include "WindowContext.h"

class AppController;

namespace xqt {

class CollectControl: public QObject {
    Q_OBJECT
    /// There is an active collection
    Q_PROPERTY(bool active READ active NOTIFY changed)
    /// Its name (without ".pdf"), and its file
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString file READ file NOTIFY changed)
    /// The colour that says "collection" in the window
    Q_PROPERTY(QString color READ color CONSTANT)
    /// Its tab in this window (-1: not open here)
    Q_PROPERTY(int tab READ tab NOTIFY tabChanged)

public:
    CollectControl(const WindowContext& window, AppController& controller);
    ~CollectControl() override;

    bool active() const;
    QString name() const;
    QString file() const;
    static QString color() { return QStringLiteral("#0b8a6f"); }
    int tab() const;

    /// Send something. `what`: "text" (the selected text), "mark" (the mark tapped), "comment" (the selected one),
    /// "selection", "picture" (the last snip or copied page), "page:<number>" (from 0). `where`: "active" (none yet:
    /// "new"), "new" (Collections/Collection <n>.pdf), "file" (`url`; a file that is not there is made), "clipboard"
    /// (Copy with source). `reference`: from the document beside. `withoutLink`: also from a document without a file
    /// (else sourceWithoutFile asks). True: sent, or on its way (a picture is drawn first).
    Q_INVOKABLE bool send(const QString& what, const QString& where = QStringLiteral("active"), const QUrl& url = {},
                          bool reference = false, bool withoutLink = false);
    /// Open the choices
    Q_INVOKABLE void choose(const QString& what, bool reference) { Q_EMIT choicesWanted(QString(), what, reference); }
    /// Take back the last Send (the message's Undo); says so if something was changed since
    Q_INVOKABLE bool undoLast();
    /// Show the card sent last
    Q_INVOKABLE void showLast();

    /// "Collect here": whether a tab's document can be a collection (a PDF), and make it the active one
    Q_INVOKABLE bool canCollectIn(int tab) const;
    Q_INVOKABLE bool collectIn(int tab);
    Q_INVOKABLE void stop();
    /// Show the active collection (opened if it is not)
    Q_INVOKABLE bool open();
    /// Where "New collection elsewhere…" and "Existing PDF…" begin (a folder)
    Q_INVOKABLE QUrl folder() const;
    /// Whether a tab's document has cards (Tidy up is offered), and restack them
    Q_INVOKABLE bool hasCards(int tab) const;
    Q_INVOKABLE bool tidyUp(int tab);

    /// A picture was copied (a snip, a page): the one "picture" sends. `text`: the message about it
    void offerPicture(DocumentSession& from, const QByteArray& png, int page, const QRectF& area, const QString& text);
    /// A tab is closed by the user: that of the active collection ends collecting
    void tabClosing(int index);

Q_SIGNALS:
    void changed();
    void tabChanged();
    /// Tidy up was asked for: done, or there was nothing to do
    void tidied(bool done);
    /// Something was sent (the message, with Undo and Show)
    void sent(const QString& text);
    /// A picture was copied that can be sent
    void pictureOffered(const QString& text);
    /// It was not, and the choices are needed (the active collection is gone, or cannot be written)
    void choicesWanted(const QString& why, const QString& what, bool reference);
    /// The source has no file to link to: save it first, or send without a link
    void sourceWithoutFile(const QString& what, const QString& where, const QUrl& url, bool reference);

private:
    /// A collection that is open: its document and the window it is in
    struct Sink {
        AppController* window = nullptr;
        QPointer<DocumentSession> session;
    };
    struct Offered {
        QPointer<DocumentSession> session;
        QByteArray png;
        int page = 0;
        QRectF area;
    };
    std::optional<Sink> findOpen(const fs::path& file) const;
    /// Open a collection behind the current document (made if it is not there); nullopt with `why`
    std::optional<Sink> openSink(const fs::path& file, QString& why);
    fs::path newFile(QString& why) const;
    bool finish(collected::Item item, UndoActionPtr sourceStep, QPointer<DocumentSession> source, size_t page,
                const QRectF& area, const QString& where, const fs::path& target, const QString& what, bool reference);
    void save(DocumentSession& collection);
    void follow();

    WindowContext window;
    AppController& controller;
    Offered offered;
    std::shared_ptr<tiedundo::Handle> last;
    QPointer<DocumentSession> lastCollection;
    collected::Put lastPut;
    QPointer<DocumentSession> followed;
    /// The collections this window saves now, and whether something was sent to them meanwhile
    std::map<const DocumentSession*, bool> saving;
};

}  // namespace xqt
