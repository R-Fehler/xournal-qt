/*
 * xournal-qt: a recording for the tests of memos and recordings.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <filesystem>
#include <vector>

#include <gtest/gtest.h>

#include "audio/OggVorbis.h"

namespace xqt::test {

/// An Ogg Vorbis file of `seconds` (makes its folder)
inline void writeOgg(const std::filesystem::path& file, int seconds) {
    std::filesystem::create_directories(file.parent_path());
    audio::VorbisWriter w;
    ASSERT_TRUE(w.open(file, 16000)) << file;
    const std::vector<float> samples(16000 * static_cast<size_t>(seconds), 0.1f);
    ASSERT_TRUE(w.write(samples.data(), samples.size()));
    ASSERT_TRUE(w.close());
}

}  // namespace xqt::test
