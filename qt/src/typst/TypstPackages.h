/*
 * xournal-qt: Typst packages (qt/docs/features/typst.md, "Packages"). The compiler finds them in Typst's own package
 * folders and names those it did not find; the app downloads them from Typst Universe only after the user agreed to
 * the list (TypstDocument), and the Rust library unpacks them into the folder of downloaded packages. A package of
 * another namespace ("@local/…") can come from a tag of a public Git repository the user names; its address is kept
 * beside it, so the next version is offered from there too.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>
#include <functional>

namespace xqt::typst {

/// The archive of a package of Typst Universe ("@preview/name:1.2.3"); invalid for any other.
QUrl packageUrl(const QString& spec);
/// The archives of the tag of a package's version in a Git repository ("https://github.com/owner/name", also without
/// "https://" or with ".git"), to be tried in this order: tag "v1.2.3", then "1.2.3". GitHub, GitLab (any host with
/// "gitlab" in its name) and Gitea's (Codeberg's) forms. Empty: not a repository's address, or a spec of Typst Universe.
QList<QUrl> repositoryArchives(const QString& repository, const QString& spec);
/// The repository a package came from before (any of its versions), as the user wrote it; "" if none.
QString rememberedRepository(const QString& spec);
void rememberRepository(const QString& spec, const QString& repository);

/// Unpack a downloaded archive where the compiler finds it (any thread). `fromRepository`: a Git tag's archive, into
/// localPackageFolder; else Typst Universe's, into downloadedPackageFolder. False and `error` if it cannot.
bool installPackage(const QString& spec, const QByteArray& archive, bool fromRepository, QString* error);
using PackageInstaller = std::function<bool(const QString& spec, const QByteArray& archive, bool fromRepository,
                                            QString* error)>;
/// Tests: unpack with this instead of the Rust library; {}: the library again.
void setPackageInstaller(PackageInstaller f);
/// Where packages put there by hand are looked for (TYPST_PACKAGE_PATH, or the system's data folder + typst/packages)
QString localPackageFolder();
/// Where downloaded packages go ("": unknown, as the Rust library is not there)
QString downloadedPackageFolder();

}  // namespace xqt::typst
