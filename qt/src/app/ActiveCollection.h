/*
 * xournal-qt: the collection marked passages and pictures are sent to (qt/docs/features/collections.md): one for the
 * running app, kept in the settings, so it is there again at the next start. The windows use it (CollectControl).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QObject>

#include "filesystem.h"

class Settings;

namespace xqt {

class ActiveCollection: public QObject {
    Q_OBJECT
public:
    explicit ActiveCollection(Settings& settings);

    /// Empty: none
    const fs::path& file() const { return path; }
    void set(const fs::path& file);
    /// A file or folder was moved or renamed
    void remap(const fs::path& from, const fs::path& to);

Q_SIGNALS:
    void changed();

private:
    Settings& settings;
    fs::path path;
};

}  // namespace xqt
