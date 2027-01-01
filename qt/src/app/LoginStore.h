/*
 * xournal-qt: where the logins of git servers stay when the app is closed (qt/docs/features/git.md, "Login"): the system's
 * keychain, by QtKeychain. Behind an interface: tests have one of their own, and nothing but the app itself (main.cpp)
 * ever opens the real one.
 *
 * What cannot be read is no error for the user: the login is asked for again. Nothing is ever kept unencrypted.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QString>
#include <functional>
#include <memory>
#include <optional>

#include "git/GitHttp.h"

namespace xqt {

class LoginStore {
public:
    virtual ~LoginStore() = default;

    /// There is one that can be asked. (It may still refuse: locked, or no service behind it.)
    virtual bool available() const = 0;
    /// The login of a server (git::serverOf), or none: not there, or it may not be read. It may ask the user to open the
    /// keychain, so the answer can take long or never come. All answers come on the GUI thread.
    virtual void read(const QString& server, std::function<void(std::optional<git::Login>)> then) = 0;
    /// `problem`: why it was not kept ("": it was)
    virtual void write(const QString& server, const git::Login& login, std::function<void(QString problem)> then) = 0;
    /// `problem`: why it may still be there ("": it is not, or never was)
    virtual void remove(const QString& server, std::function<void(QString problem)> then) = 0;

    /// The one in use; null: logins are kept until the app is closed
    static LoginStore* instance();
    static void setInstance(LoginStore* store);
    /// The system's keychain (null: built without one)
    static std::unique_ptr<LoginStore> ofTheSystem();
};

}  // namespace xqt
