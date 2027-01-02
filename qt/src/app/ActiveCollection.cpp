#include "ActiveCollection.h"

#include <string>

#include "control/settings/Settings.h"
#include "shell/DocumentFiles.h"

namespace xqt {

namespace {
constexpr const char* CUSTOM = "xournalQt";
constexpr const char* KEY = "activeCollection";
}  // namespace

ActiveCollection::ActiveCollection(Settings& settings): settings(settings) {
    std::string stored;
    settings.getCustomElement(CUSTOM).getString(KEY, stored);
    path = fs::path(stored);
}

void ActiveCollection::set(const fs::path& file) {
    if (file == path) {
        return;
    }
    path = file;
    settings.getCustomElement(CUSTOM).setString(KEY, path.string());
    settings.customSettingsChanged();
    Q_EMIT changed();
}

void ActiveCollection::remap(const fs::path& from, const fs::path& to) {
    if (!path.empty()) {
        set(DocumentFiles::remap(path, from, to));
    }
}

}  // namespace xqt
