/*
 * xournal-qt: the table of the Rust library's functions (TypstLibrary.h). For the module's own files only.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include "xqt_rust.h"

namespace xqt::typst {

struct Functions {
    decltype(&::xqt_rust_abi_version) abiVersion = nullptr;
    decltype(&::xqt_rust_bytes_free) bytesFree = nullptr;
    decltype(&::xqt_rust_string_free) stringFree = nullptr;
    decltype(&::xqt_typst_version) version = nullptr;
    decltype(&::xqt_typst_abandoned) abandoned = nullptr;
    decltype(&::xqt_typst_engine_new) engineNew = nullptr;
    decltype(&::xqt_typst_engine_free) engineFree = nullptr;
    decltype(&::xqt_typst_cancel) cancel = nullptr;
    decltype(&::xqt_typst_compile) compile = nullptr;
    decltype(&::xqt_typst_result_free) resultFree = nullptr;
    decltype(&::xqt_typst_take_document) takeDocument = nullptr;
    decltype(&::xqt_typst_document_free) documentFree = nullptr;
    decltype(&::xqt_typst_place_at) placeAt = nullptr;
    decltype(&::xqt_typst_spot_of) spotOf = nullptr;
    decltype(&::xqt_typst_document_pdf) documentPdf = nullptr;
    decltype(&::xqt_typst_suggest) suggest = nullptr;
    decltype(&::xqt_typst_describe) describe = nullptr;
    decltype(&::xqt_typst_definition) definition = nullptr;
    decltype(&::xqt_typst_landmarks) landmarks = nullptr;
    decltype(&::xqt_typst_install_package) installPackage = nullptr;
    decltype(&::xqt_typst_package_cache) packageCache = nullptr;
};

}  // namespace xqt::typst
