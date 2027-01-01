#include "LinkRewrite.h"

#include <algorithm>
#include <cctype>

#include "model/Document.h"
#include "model/Element.h"
#include "model/Layer.h"
#include "model/Text.h"
#include "model/XojPage.h"

#include "DocumentFiles.h"
#include "Paths.h"
#include "WikiFiles.h"
#include "session/DocumentLink.h"
#include "session/DocumentSession.h"
#include "session/FileIo.h"
#include "session/TextFile.h"

namespace xqt::LinkRewrite {

namespace {
fs::path remapAll(fs::path p, const Moves& moves) {
    for (const auto& [from, to]: moves) {
        p = DocumentFiles::remap(p, from, to);
    }
    return p;
}

Moves inverse(const Moves& moves) {
    Moves back;
    for (auto it = moves.rbegin(); it != moves.rend(); ++it) {
        back.emplace_back(it->second, it->first);
    }
    return back;
}

bool fileExists(const fs::path& p) {
    std::error_code ec;
    return fs::exists(p, ec);
}

/// The path part of a link as written, encoded as links::write writes it.
QString encodedPath(const QString& path) {
    links::Link l;
    l.path = path;
    return links::write(l);
}

/// How a wiki link's path `name` reads that meant `before` and means `after` now, in a document at `holder`: with its
/// extension if it had it, with folders (from where they began) if it had some.
QString renamedWiki(const QString& name, const fs::path& before, const fs::path& after, const fs::path& holder) {
    const bool whole = name.section(QLatin1Char('/'), -1).compare(qstr(before.filename()), Qt::CaseInsensitive) == 0;
    const auto shown = [&](fs::path p) {
        return qstr((whole ? p : p.replace_filename(after.stem())).generic_string());
    };
    if (!name.contains(QLatin1Char('/'))) {
        return shown(after.filename());
    }
    if (name.startsWith(QLatin1Char('.'))) {  // (from the document's folder)
        return shown(fs::path(links::relativePath(holder, after).toStdString()));
    }
    const QString top = name.startsWith(QLatin1Char('/')) ? QStringLiteral("/") : QString();
    fs::path base = before.parent_path();
    for (qsizetype i = name.mid(top.size()).count(QLatin1Char('/')); i > 0; --i) {
        base = base.parent_path();
    }
    const fs::path inside = after.lexically_relative(base);
    if (inside.empty() || *inside.begin() == "..") {
        return shown(after.filename());  // (it left that folder: by its name)
    }
    return top + shown(inside);
}

/// Replace `from` where it is a link target: after one of `before`, followed by one of `after` (or the end).
int replaceTargets(std::string& text, const std::string& from, const std::string& to,
                   const std::vector<std::string>& before, const std::string& after) {
    if (from.empty()) {
        return 0;
    }
    int count = 0;
    for (const std::string& prefix: before) {
        const std::string needle = prefix + from;
        size_t at = 0;
        while ((at = text.find(needle, at)) != std::string::npos) {
            const size_t end = at + needle.size();
            if (end < text.size() && after.find(text[end]) == std::string::npos) {
                at = end;
                continue;
            }
            text.replace(at + prefix.size(), from.size(), to);
            at += prefix.size() + to.size();
            ++count;
        }
    }
    return count;
}
}  // namespace

std::vector<Plan> plan(const std::vector<Source>& sources, const Moves& moves, const std::vector<fs::path>& files) {
    std::vector<Plan> plans;
    if (moves.empty()) {
        return plans;
    }
    const Moves back = inverse(moves);
    // The documents as they were, for the names of wiki links
    std::vector<fs::path> had;
    for (const fs::path& f: files) {
        had.push_back(fileExists(f) ? remapAll(f, back) : f);
    }
    for (const auto& [from, to]: moves) {
        if (from.has_extension()) {
            had.push_back(from);
        }
    }
    const WikiFiles wiki(had);
    for (const Source& s: sources) {
        // Where the document was and is (the index may have taken over the move already, or not)
        const bool there = fileExists(s.file);
        const fs::path now = there ? s.file : remapAll(s.file, moves);
        const fs::path before = there ? remapAll(s.file, back) : s.file;
        Plan p;
        p.file = now;
        for (const QString& written: s.links) {
            const auto link = links::parse(written);
            if (!link || link->path.isEmpty()) {
                continue;
            }
            const fs::path linkPath(link->path.toStdString());
            const fs::path oldTarget = links::resolvePath(before.parent_path(), link->path);
            const fs::path newTarget = remapAll(oldTarget, moves);
            if (newTarget == oldTarget && now.parent_path() == before.parent_path()) {
                continue;  // neither the document nor what it links to moved
            }
            const qsizetype hash = written.indexOf(QLatin1Char('#'));
            const QString fragment = hash < 0 ? QString() : written.mid(hash);
            const QString newPath = linkPath.is_absolute() ? QString::fromStdString(newTarget.generic_string())
                                                           : links::relativePath(now, newTarget);
            if (newPath == link->path) {
                continue;  // (it reads the same from the new place)
            }
            QString from = written.trimmed();
            if (from.startsWith(QLatin1Char('<')) && from.endsWith(QLatin1Char('>'))) {
                from = from.mid(1, from.size() - 2);
            }
            p.changes.push_back({from, encodedPath(newPath) + fragment, false});
        }
        // Wiki links name a document: those that mean a renamed one get its new name, those with folders in them
        // follow it
        for (const QString& written: s.wikiLinks) {
            const auto link = links::parseWiki(written);
            if (!link || link->path.isEmpty()) {
                continue;
            }
            const fs::path oldTarget = wiki.find(link->path, before.parent_path());
            const fs::path newTarget = remapAll(oldTarget, moves);
            if (oldTarget.empty() || newTarget == oldTarget || !DocumentFiles::isDocumentFile(newTarget)) {
                continue;
            }
            const qsizetype hash = written.indexOf(QLatin1Char('#'));
            const QString name = renamedWiki(link->path, oldTarget, newTarget, now);
            if (name.compare(link->path, Qt::CaseInsensitive) != 0) {
                p.changes.push_back({written, name + (hash < 0 ? QString() : written.mid(hash)), true});
            }
        }
        if (!p.changes.empty()) {
            plans.push_back(std::move(p));
        }
    }
    return plans;
}

int rewriteMarkdown(std::string& text, const std::vector<Change>& changes) {
    int count = 0;
    for (const Change& c: changes) {
        const std::string from = c.from.toStdString();
        const std::string to = c.to.toStdString();
        if (c.wiki) {
            count += replaceTargets(text, from, to, {"[["}, "]|\\");
        } else {
            count += replaceTargets(text, from, to, {"](", "](<", "]: ", "]:"}, ")> \t\"'\n\r");
        }
    }
    return count;
}

int rewriteDocument(Document& doc, const std::vector<Change>& changes) {
    int count = 0;
    for (size_t i = 0; i < doc.getPageCount(); ++i) {
        const PageRef page = doc.getPage(i);
        for (Layer* layer: page->getLayers()) {
            for (const Element* e: layer->getElementsView()) {
                if (e->getType() != ELEMENT_TEXT) {
                    continue;
                }
                auto* text = const_cast<Text*>(static_cast<const Text*>(e));  // (the caller's document, locked)
                std::string content = text->getText();
                if (const int n = rewriteMarkdown(content, changes); n > 0) {
                    text->setText(content);
                    count += n;
                }
            }
        }
    }
    return count;
}

int rewriteFile(const fs::path& file, const std::vector<Change>& changes, std::string& error) {
    const fileio::FileWriteLock lock(file);  // (read and written again as one: a save of the file waits, and the reverse)
    if (DocumentFiles::isMarkdownFile(file)) {
        TextFile t;
        if (!t.load(file, TextFile::Kind::Markdown, error)) {
            return -1;
        }
        std::string text = t.text();
        const int n = rewriteMarkdown(text, changes);
        if (n > 0 && !t.save(text, error)) {
            return -1;
        }
        return n;
    }
    std::string ext = file.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext != ".xopp") {
        return 0;  // (a hybrid PDF, an old .xoj: not written here)
    }
    auto loaded = DocumentSession::loadFile(file);
    if (!loaded.document) {
        error = loaded.error;
        return -1;
    }
    const int n = rewriteDocument(*loaded.document, changes);
    if (n > 0) {
        const auto saved = DocumentSession::writeDocument(*loaded.document, file);
        if (!saved.ok) {
            error = saved.error;
            return -1;
        }
    }
    return n;
}

}  // namespace xqt::LinkRewrite
