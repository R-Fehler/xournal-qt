#include "SourceLanguages.h"

#include <QFileInfo>

#include "editor/MarkdownLanguage.h"
#include "editor/SourceCode.h"
#include "typst/TypstLanguage.h"

namespace xqt {

std::unique_ptr<SourceLanguage> plainLanguageOf(const QString& file) {
    const QFileInfo info(file);
    const QString name = (info.suffix().isEmpty() ? info.fileName() : info.suffix()).toLower();
    for (const char* prose: {"txt", "text", "log", "readme", "license", "copying", "authors", "todo"}) {
        if (name == QLatin1String(prose)) {
            return std::make_unique<SourceLanguage>();
        }
    }
    return std::make_unique<CodeLanguage>(name, true);
}

std::unique_ptr<SourceLanguage> languageOf(const QString& file) {
    const QString suffix = QFileInfo(file).suffix().toLower();
    if (suffix == QLatin1String("md") || suffix == QLatin1String("markdown")) {
        return std::make_unique<MarkdownLanguage>();
    }
    if (suffix == QLatin1String("typ")) {
        return std::make_unique<typst::TypstLanguage>();
    }
    return plainLanguageOf(file);
}

}  // namespace xqt
