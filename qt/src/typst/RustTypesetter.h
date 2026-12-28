/*
 * xournal-qt: Typst, from the Rust library (Typesetter.h, TypstLibrary.h; qt/rust/include/xqt_rust.h).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <memory>

#include "Typesetter.h"

namespace xqt::typst {

/// Compilations given up that still run: with this many no new one starts (each may use a processor and memory).
constexpr int MAX_ABANDONED = 3;
/// What the compiler may take of the machine's memory: a quarter of it, between 512 MB and 2 GB.
quint64 memoryLimit();

/// Typst from the library; nullptr and `why` without it, or when too many compilations were given up.
std::unique_ptr<Typesetter> makeRustTypesetter(QString* why);

}  // namespace xqt::typst
