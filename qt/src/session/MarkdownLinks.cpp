#include "MarkdownLinks.h"

#include <algorithm>

#include <QMimeData>

#include "model/Element.h"
#include "model/Layer.h"
#include "model/Text.h"

#include "DocumentLink.h"
#include "MdDocument.h"
#include "MdPassages.h"

namespace xqt::links {

namespace {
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

std::string carried(const std::string& text, const fs::path& from, const fs::path& to) {
    if (from.empty() || from == to || (text.find("](") == std::string::npos && text.find("]:") == std::string::npos)) {
        return text;
    }
    const md::Document doc = md::parse(text);
    const std::vector<md::LinkTarget> textLinks = md::linksOf(doc);  // (the pictures are not among them)
    std::vector<Change> changes;
    for (size_t i = 0; i < doc.links.size(); ++i) {
        const std::string& written = doc.links[i];
        if (i < doc.wikiLinks.size() && doc.wikiLinks[i]) {
            continue;
        }
        const auto link = parse(QString::fromStdString(written));
        if (!link) {
            continue;  // (a web address and the like)
        }
        const bool picture = std::find(textLinks.begin(), textLinks.end(), md::LinkTarget{written, false}) ==
                             textLinks.end();
        fs::path target = from;  // (a place in the document itself)
        if (!link->path.isEmpty()) {
            if (fs::path(link->path.toStdString()).is_absolute() || from.parent_path() == to.parent_path()) {
                continue;
            }
            target = resolvePath(from.parent_path(), link->path);
            std::error_code ec;
            if (picture && !fs::exists(target, ec)) {
                continue;  // (carried inside the document: it is found by its name, qt/docs/features/md-images.md)
            }
        } else if (picture) {
            continue;
        }
        Link there;
        there.path = to.empty() ? QString::fromStdString(target.generic_string()) : relativePath(to, target);
        const QString asWritten = QString::fromStdString(written);
        const qsizetype hash = asWritten.indexOf(QLatin1Char('#'));
        changes.push_back({asWritten, write(there) + (hash < 0 ? QString() : asWritten.mid(hash)), false});
    }
    std::string out = text;
    rewriteMarkdown(out, changes);
    return out;
}

bool carry(Element& element, const fs::path& from, const fs::path& to) {
    if (element.getType() != ELEMENT_TEXT) {
        return false;
    }
    auto& text = static_cast<Text&>(element);
    const std::string now = carried(text.getText(), from, to);
    if (now == text.getText()) {
        return false;
    }
    text.setText(now);
    return true;
}

bool carry(Layer& layer, const fs::path& from, const fs::path& to) {
    bool changed = false;
    for (auto& e: layer.getElements()) {
        changed = carry(*e, from, to) || changed;
    }
    return changed;
}

void setHolder(QMimeData& mime, const fs::path& file) {
    if (!file.empty()) {
        mime.setData(HOLDER_MIME, QByteArray::fromStdString(file.generic_string()));
    }
}

fs::path holderOf(const QMimeData* mime) {
    return mime ? fs::path(mime->data(HOLDER_MIME).toStdString()) : fs::path();
}

}  // namespace xqt::links
