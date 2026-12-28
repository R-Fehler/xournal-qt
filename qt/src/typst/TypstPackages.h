/*
 * xournal-qt: Typst packages (qt/docs/features/typst.md, "Packages"). The compiler finds them in Typst's own package
 * folders and names those it did not find; the app downloads them from Typst Universe only after the user agreed to
 * the list (TypstDocument), and the Rust library unpacks them into the folder of downloaded packages.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>
#include <functional>

namespace xqt::typst {

/// The archive of a package of Typst Universe ("@preview/name:1.2.3"); invalid for any other.
QUrl packageUrl(const QString& spec);
/// Unpack a downloaded archive where the compiler finds it (any thread). False and `error` if it cannot.
bool installPackage(const QString& spec, const QByteArray& archive, QString* error);
/// Tests: unpack with this instead of the Rust library; {}: the library again.
void setPackageInstaller(std::function<bool(const QString& spec, const QByteArray& archive, QString* error)> f);
/// Where packages put there by hand are looked for (TYPST_PACKAGE_PATH, or the system's data folder + typst/packages)
QString localPackageFolder();
/// Where downloaded packages go ("": unknown, as the Rust library is not there)
QString downloadedPackageFolder();

}  // namespace xqt::typst
