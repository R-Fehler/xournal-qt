/*
 * xournal-qt: the keyboard shortcuts of the window - the list for the cheat sheet and the settings, and the keys
 * the QML Shortcut items use.
 *
 * Every action has an id ("undo"), a name, a group and default keys. Defaults of the usual actions come from Qt,
 * so they follow the platform. What the user changes is kept in the settings ("shortcuts"), and `revision` changes
 * with it so the bindings in QML pick up the new keys at once.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <map>
#include <string>
#include <vector>

#include <QAbstractListModel>
#include <QKeySequence>
#include <QStringList>

class Settings;

namespace xqt {

class ShortcutsModel final: public QAbstractListModel {
    Q_OBJECT
    /// Changes whenever a shortcut changes (QML bindings follow it)
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(int count READ rowCount NOTIFY changed)
public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        GroupRole,
        /// What the user sees ("Ctrl+Z"), the first of the keys
        KeysRole,
        DefaultKeysRole,
        IsDefaultRole,
        /// Another action uses the same keys
        ConflictRole
    };

    /// What has keys: its id, its name and group as they are shown, its default keys.
    struct Action {
        QString id;
        QString name;
        QString group;
        QStringList defaults;
    };

    /// The window's shortcuts
    explicit ShortcutsModel(Settings& settings, QObject* parent = nullptr);
    /// Keys that mean something in one place only (the source editor), so that they may be the window's as well: the
    /// user's changes are kept under `storedAs`.
    ShortcutsModel(Settings& settings, std::vector<Action> actions, std::string storedAs, QObject* parent = nullptr);
    /// The same actions with other default keys (another keymap); the user's own changes stay.
    void setDefaults(std::vector<Action> actions);

    int revision() const { return rev; }
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// The keys of an action, for a QML Shortcut ("Ctrl+Z", ...).
    Q_INVOKABLE QStringList keys(const QString& id) const;
    /// The name of the action that uses these keys already ("" if none).
    Q_INVOKABLE QString conflict(const QString& id, const QString& keys) const;
    /// Give the action other keys (empty: back to the default). Returns false if the keys make no sense.
    Q_INVOKABLE bool setKeys(const QString& id, const QString& keys);
    Q_INVOKABLE void resetAll();
    /// Key combination of a QML key event (key | modifiers) as text ("Ctrl+Shift+P").
    Q_INVOKABLE QString keyText(int combination) const;
    /// The actions, for the cheat sheet: [{ group, name, keys }] in the order of the groups.
    Q_INVOKABLE QVariantList sheet() const;

    /// The commands of the plugins (qt/docs/features/plugins.md), the group "Plugins" at the end; ids
    /// "plugin:<id>/<command>". A default key is kept only when it has Ctrl, Alt or Meta and no other action uses it
    /// (a plugin never takes a key of the app, nor Esc or Back): the user can give it one in Settings → Shortcuts.
    struct PluginAction {
        QString id;
        QString name;
        QString keys;
    };
    void setPluginActions(const std::vector<PluginAction>& list);

Q_SIGNALS:
    void changed();

private:
    /// No keys twice: the action that comes first in the list keeps them.
    void unique();
    void load();
    const Action* find(const QString& id) const;
    void store();

    Settings& settings;
    const std::string storedAs;
    std::vector<Action> actions;
    std::map<QString, QString> custom;  ///< id -> keys of the user
    int rev = 0;
};

}  // namespace xqt
