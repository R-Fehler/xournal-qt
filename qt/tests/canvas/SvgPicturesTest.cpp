/*
 * SVG pictures of the Markdown text (MdImageDecoder, qt/docs/features/md-images.md): sharp at any zoom, and lines and
 * letters in a PDF, not pixels.
 */
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include <QLibraryInfo>
#include <QTemporaryDir>
#include <QVersionNumber>
#include <cairo-pdf.h>
#include <gtest/gtest.h>
#include <poppler.h>

#include "canvas/MdImageDecoder.h"
#include "markdown/MdImages.h"

using namespace xqt::md;
namespace fs = std::filesystem;

namespace {
class SvgPicturesTest: public ::testing::Test {
protected:
    void SetUp() override {
        xqt::MdImageDecoder::install();
        ASSERT_TRUE(tmp.isValid());
        file = fs::path(tmp.path().toStdString()) / "plot.svg";
        std::ofstream(file) << R"(<svg xmlns="http://www.w3.org/2000/svg" width="100" height="50" viewBox="0 0 100 50">
<rect width="100" height="50" fill="white"/><rect x="50" width="50" height="50" fill="black"/>
<text x="5" y="20" font-family="sans-serif" font-size="10">Speed</text></svg>)";
    }
    /// How many pixels of a row across the edge between white and black are neither
    int blurred(double zoom) {
        const auto info = images::info(file.string());
        EXPECT_EQ(info.state, images::Info::State::Ok);
        const int w = 200, h = 20;
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        cairo_t* cr = cairo_create(s);
        cairo_translate(cr, 100 - 50 * zoom, -30 * zoom);  // (its edge in the middle)
        cairo_scale(cr, zoom, zoom);
        images::draw(cr, info, 0, 0, 100, 50);
        cairo_destroy(cr);
        cairo_surface_flush(s);
        const auto* row = reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(s) + 10 * cairo_image_surface_get_stride(s));
        int out = 0;
        for (int x = 0; x < w; ++x) {
            const int g = static_cast<int>(row[x] >> 8 & 0xff);
            out += g > 12 && g < 243 ? 1 : 0;
        }
        EXPECT_GT(row[60] & 0xff, 240U);
        EXPECT_LT(row[140] & 0xff, 12U);
        cairo_surface_destroy(s);
        return out;
    }
    QTemporaryDir tmp;
    fs::path file;
};
}  // namespace

TEST_F(SvgPicturesTest, sharpAtAnyZoom) {
    EXPECT_LE(blurred(1), 2);
    EXPECT_LE(blurred(3), 3);
    EXPECT_LE(blurred(7.3), 3) << "its natural size drawn larger would be seven pixels and more";
    EXPECT_LE(blurred(60), 3) << "too large to be kept as pixels: drawn as lines";
}

TEST_F(SvgPicturesTest, linesAndLettersInAPdf) {
    const fs::path pdf = file.parent_path() / "out.pdf";
    cairo_surface_t* s = cairo_pdf_surface_create(pdf.string().c_str(), 200, 200);
    cairo_t* cr = cairo_create(s);
    images::draw(cr, images::info(file.string()), 20, 20, 150, 75);
    EXPECT_EQ(cairo_status(cr), CAIRO_STATUS_SUCCESS);
    cairo_destroy(cr);
    cairo_surface_finish(s);
    cairo_surface_destroy(s);
    char* uri = g_filename_to_uri(pdf.string().c_str(), nullptr, nullptr);
    PopplerDocument* doc = poppler_document_new_from_file(uri, nullptr, nullptr);
    g_free(uri);
    ASSERT_NE(doc, nullptr);
    PopplerPage* page = poppler_document_get_page(doc, 0);
    char* text = poppler_page_get_text(page);
    if (QLibraryInfo::version() >= QVersionNumber(6, 10)) {  // (Qt 6.8 draws an SVG's letters as outlines, whatever the font)
        EXPECT_NE(std::string(text).find("Speed"), std::string::npos) << text;
    }
    GList* pictures = poppler_page_get_image_mapping(page);
    EXPECT_EQ(g_list_length(pictures), 0U) << "no pixels";
    poppler_page_free_image_mapping(pictures);
    // At its place, in its size
    cairo_surface_t* seen = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 200, 200);
    cr = cairo_create(seen);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    poppler_page_render(page, cr);
    cairo_destroy(cr);
    cairo_surface_flush(seen);
    const auto at = [&](int x, int y) {
        return reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(seen) + y * cairo_image_surface_get_stride(seen))[x] & 0xff;
    };
    EXPECT_LT(at(100, 90), 12U);
    EXPECT_LT(at(167, 22), 12U);
    EXPECT_GT(at(90, 90), 240U);
    EXPECT_GT(at(173, 60), 240U);
    EXPECT_GT(at(130, 98), 240U);
    int ink = 0;  // (the letters, with every Qt)
    for (int y = 35; y < 55; ++y) {
        for (int x = 26; x < 80; ++x) {
            ink += at(x, y) < 128 ? 1 : 0;
        }
    }
    EXPECT_GT(ink, 40) << "the letters are drawn";
    cairo_surface_destroy(seen);
    g_free(text);
    g_object_unref(page);
    g_object_unref(doc);
}
