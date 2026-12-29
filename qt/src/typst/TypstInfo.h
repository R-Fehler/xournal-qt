/*
 * xournal-qt: what Typst documents run on, for `xournal-qt --typst-info` and the CI's smoke tests of the packages
 * (qt/docs/development/releasing.md, "Typst"): the Rust library, and a sample document made with it.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <string>

namespace xqt::typst {

struct Report {
    std::string text;  ///< lines, UTF-8
    bool ok = false;   ///< the library is there and made the sample's pages
};
/// Looks for the library and makes a document of two pages with it, with a formula and a file of its folder.
Report describe();

}  // namespace xqt::typst
