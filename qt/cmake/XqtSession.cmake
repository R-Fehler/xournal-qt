# Qt-side application libraries: per-tab document sessions + shared application context.

# Runtime resources in the build tree (the install layout is <prefix>/share/xournal-qt).
set(XQT_BUILD_RESOURCE_DIR "${CMAKE_BINARY_DIR}/share/xournal-qt")
configure_file("${XOJ_UPSTREAM_DIR}/resources-templates/pagetemplates.ini.in"
    "${XQT_BUILD_RESOURCE_DIR}/pagetemplates.ini" COPYONLY)
file(COPY "${XOJ_UPSTREAM_DIR}/palettes" DESTINATION "${XQT_BUILD_RESOURCE_DIR}")
# The colour emoji font and its license (qt/resources/fonts/README.md): a file that fontconfig reads, <resources>/fonts
foreach(_xqt_font XqtEmoji.ttf LICENSE-NotoColorEmoji.txt)
    configure_file("${CMAKE_CURRENT_LIST_DIR}/../resources/fonts/${_xqt_font}" "${XQT_BUILD_RESOURCE_DIR}/fonts/${_xqt_font}"
        COPYONLY)
endforeach()

# The built-in stickers (qt/resources/stickers/<collection>/: .xopp, names.json; collections.json, LICENCE.md; made by
# its generate.py, which is not copied): <resources>/stickers, read-only (qt/docs/features/stickers.md, "Built in").
# Installed with the resources by XqtPackage.cmake; on Android in the APK's /xqt-share resources (XqtAndroid.cmake).
file(GLOB_RECURSE _xqt_sticker_files LIST_DIRECTORIES false CONFIGURE_DEPENDS RELATIVE
    "${CMAKE_CURRENT_LIST_DIR}/../resources/stickers" "${CMAKE_CURRENT_LIST_DIR}/../resources/stickers/*")
foreach(_xqt_file ${_xqt_sticker_files})
    if(NOT _xqt_file MATCHES "\\.py$")
        configure_file("${CMAKE_CURRENT_LIST_DIR}/../resources/stickers/${_xqt_file}"
            "${XQT_BUILD_RESOURCE_DIR}/stickers/${_xqt_file}" COPYONLY)
    endif()
endforeach()

# The sRGB profile of archive PDFs (qt/resources/icc/README.md), compiled in as bytes
set(XQT_SRGB_ICC "${CMAKE_CURRENT_LIST_DIR}/../resources/icc/sRGB.icc")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${XQT_SRGB_ICC}")
file(READ "${XQT_SRGB_ICC}" XQT_SRGB_HEX HEX)
file(SIZE "${XQT_SRGB_ICC}" XQT_SRGB_SIZE)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," XQT_SRGB_BYTES "${XQT_SRGB_HEX}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/generated/SrgbIcc.cpp" CONTENT
"// Generated from qt/resources/icc/sRGB.icc by XqtSession.cmake
namespace xqt::ArchivePdf {
extern const unsigned char SRGB_ICC[] = {
${XQT_SRGB_BYTES}
};
extern const unsigned long SRGB_ICC_SIZE = ${XQT_SRGB_SIZE};
}  // namespace xqt::ArchivePdf
" @ONLY)

add_library(xqt-session STATIC
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/AppContext.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/AppContext.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentSession.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentSession.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentSave.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/FileIo.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/FileIo.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageCopy.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageCopy.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DetachedDocument.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DetachedDocument.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentMode.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentMode.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentSaveTask.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentSearch.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentSearch.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentTextIndex.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentTextIndex.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TextMatch.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TextMatch.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TextReplace.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TextReplace.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/WordMatch.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/WordMatch.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Vocabulary.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Vocabulary.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/InkText.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/InkText.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/InkTextLayer.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/InkTextLayer.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/FuzzyMatch.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/FuzzyMatch.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/FuzzyQuery.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/FuzzyQuery.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageOrderUndoAction.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageBookmarks.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageBookmarks.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfBookmarks.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfBookmarks.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfObjectSink.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfObjectSink.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/MergedPdf.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/MergedPdf.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfEncryption.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfEncryption.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/IncrementalPdf.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/IncrementalPdf.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfRevisions.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfRevisions.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfHistory.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfHistory.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/ByteDelta.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/ByteDelta.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/VersionCache.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/VersionCache.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/VersionDiff.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/VersionDiff.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridPdf.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridPdf.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridInternal.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridCommon.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridPrepare.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridFullWrite.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridAppend.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridMarker.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridHistory.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridCache.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HybridOpen.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/ArchivePdf.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/ArchivePdf.cpp
    ${CMAKE_BINARY_DIR}/generated/SrgbIcc.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfPageKeeper.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfPageKeeper.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageOrderUndoAction.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/SequenceUndoAction.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/SequenceUndoAction.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Comments.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Comments.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/CollectedCard.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/CollectedCard.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Collection.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Collection.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TiedUndo.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TiedUndo.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/MarkdownLinks.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/MarkdownLinks.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/InlineMarkdown.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/InlineMarkdown.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/ElementData.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/ElementData.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/HeadlessViews.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/SessionActions.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/SessionActions.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageMargins.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageMargins.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PenFill.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PenFill.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PenPressure.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PenPressure.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TextFile.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TextFile.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TypesetPages.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TextDocument.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TextDocument.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Vault.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Vault.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentImages.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentImages.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PictureSaveHandler.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentLink.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentLink.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/StickyNote.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/StickyNote.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/AdoptAnnotations.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/AdoptAnnotations.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/DocumentAdopt.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/StickerFile.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/StickerFile.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TemplateFile.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/TemplateFile.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageFiles.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageFiles.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/ElementGroups.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/ElementGroups.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/ElementTimes.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/ElementTimes.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Timeline.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Timeline.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageNoteSpace.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PageNoteSpace.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Citation.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Citation.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfTitle.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfTitle.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfKeywords.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/PdfKeywords.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Tags.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/session/Tags.cpp
)
target_include_directories(xqt-session PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src" "${CMAKE_CURRENT_LIST_DIR}/../src/session")
target_link_libraries(xqt-session PUBLIC Qt6::Core xoj-render xoj-core xqt-markdown xqt-audio)
target_compile_definitions(xqt-session PRIVATE XQT_BUILD_RESOURCE_DIR="${XQT_BUILD_RESOURCE_DIR}")
set_target_properties(xqt-session PROPERTIES AUTOMOC ON)

# Canvas model: pages (port of XojPageView), layout, zoom/scroll, input (port of PenInputHandler & co.)
add_library(xqt-canvas STATIC
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/Clock.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/Clock.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/WheelGlide.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/WheelGlide.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ScrollAxis.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/DocumentLayout.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/DocumentLayout.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ViewController.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ViewController.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ScrollLock.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ScrollLock.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/AudienceRegion.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ScreenCalibration.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ScreenCalibration.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasPage.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasPage.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/LaserPointerHandler.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasView.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasView.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/Perf.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/Perf.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasMemory.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasMemory.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/GeometryToolLayer.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/GeometryToolLayer.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/GeometryToolPicture.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/GeometryToolPicture.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CurtainLayer.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CurtainLayer.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasInput.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/PenGestures.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/PenGestures.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ScratchOut.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ScratchOut.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasInput.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/PenHover.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/PenHover.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/HoverPointer.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/HoverPointer.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/TextEditor.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/TextEditor.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownSession.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownSession.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/FindReplace.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CellTexts.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/FindReplace.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/PageResize.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/PageResize.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/PageRotate.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/PageRotate.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownEditor.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownEditor.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownBoxResize.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownBoxResize.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/EmojiCompletion.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/LinkSuggestion.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/EmojiCompletion.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownFile.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownFile.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownBookmarks.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownBookmarks.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ImageFile.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/ImageFile.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MdImageDecoder.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MdImageDecoder.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownImages.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownImages.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownPictures.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MarkdownPictures.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasTextInput.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/DrawnTextSelection.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/DrawnTextSelection.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/StickyNotes.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/StickyNotes.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MixedSelection.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/MixedSelection.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/Snip.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/Snip.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasStickers.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/TodoStamp.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/TodoStamp.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasComments.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasCollect.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/CanvasGroups.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/TimelineReplay.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/TimelineReplay.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/DarkPages.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/DarkPages.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/PagePictures.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/canvas/PagePictures.cpp
)
# The CLI's "export-xopp": the .xopp of any version of a PDF with notes (PdfHistory.h; Qt only for this command)
if(TARGET xournal-qt-cli)
    target_link_libraries(xournal-qt-cli PRIVATE xqt-session)
    target_compile_definitions(xournal-qt-cli PRIVATE XQT_CLI_SESSION)
endif()

target_include_directories(xqt-canvas PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src/canvas")
target_link_libraries(xqt-canvas PUBLIC Qt6::Gui xqt-session xoj-tools xqt-editor)  # (code in a fenced block: SourceLanguage)
set_target_properties(xqt-canvas PROPERTIES AUTOMOC ON)
# SVG pictures of the Markdown text as lines in a PDF and zoomed in far (without it: as pixels)
find_package(Qt6 QUIET OPTIONAL_COMPONENTS Svg)
if(TARGET Qt6::Svg)
    target_link_libraries(xqt-canvas PRIVATE Qt6::Svg)
    target_compile_definitions(xqt-canvas PRIVATE XQT_HAVE_SVG)
else()
    message(STATUS "xournal-qt: Qt Svg not found, SVG pictures are pixels in a PDF")
endif()

if(XQT_BUILD_TESTS)
    add_executable(xqt-session-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/DocumentSessionTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/DocumentSearchTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/TextReplaceTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/FuzzyQueryTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/MergedPdfTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/HybridPdfTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/HybridPdfTestSupport.h
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/ArchivePdfTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/IncrementalSaveTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/HybridPdfBench.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/HybridMarkerTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/IncrementalPdfTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/PdfRevisionsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/PdfEncryptionTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/PdfHistoryTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/ByteDeltaTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/FileIoTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/TagsWriteTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/WriteGuardTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/LockRulesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/VersionDiffTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/BackgroundSaveTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/TextFileTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/TypesetPagesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/VaultTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/DocumentLinkTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/StickyNoteTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/AdoptAnnotationsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/StickerFileTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/TemplateFileTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/GroupsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/ElementTimesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/TimelineTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/CommentsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/CollectedCardTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/CollectionTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/TiedUndoTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/MarkdownLinksTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/NoteSpaceTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/CitationTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/BookmarksTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/AudioStorageTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/PageColorsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/session/UndoGatheringTest.cpp)
    target_link_libraries(xqt-session-tests PRIVATE xqt-session xqt-test-support Qt6::Test GTest::gtest)
    target_include_directories(xqt-session-tests PRIVATE "${TEST_CONFIG_DIR}")
    target_compile_definitions(xqt-session-tests PRIVATE XQT_BUILD_RESOURCE_DIR="${XQT_BUILD_RESOURCE_DIR}"
        # upstream Xournal++ built beside the fork (as for the golden tests): StickyNoteTest opens a file with it
        XQT_UPSTREAM_BIN="${XOJ_UPSTREAM_DIR}/../xournalpp/build/xournalpp")
    gtest_discover_tests(xqt-session-tests DISCOVERY_TIMEOUT 30 PROPERTIES LABELS session
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(xqt-canvas-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/CanvasReplayTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/DocumentLayoutTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/ScrollLockTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/GeometryToolPictureTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/MarkdownSessionTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/MarkdownEditorTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/MarkdownBoxResizeTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/MarkdownPicturesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/PageSizeTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/PageRotateTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/TextDocumentTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/FindReplaceTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/PdfTextDocumentTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/EmojiEditingTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/ScreenCalibrationTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/CommentsCanvasTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/CollectedCardCanvasTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/SecondViewTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/LinkMouseTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/MiddleClickFitTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/CurtainTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/PenStylesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/AudioDocumentTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/PenGesturesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/GroupsCanvasTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/ElementTimesCanvasTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/TimelineReplayTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/PresenterMirrorTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/CanvasRotationTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/DarkPagesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/SvgPicturesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/PdfCacheTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/canvas/ClockTest.cpp)
    target_link_libraries(xqt-canvas-tests PRIVATE xqt-canvas xqt-test-support Qt6::Test GTest::gtest)
    target_compile_definitions(xqt-canvas-tests PRIVATE XQT_BUILD_RESOURCE_DIR="${XQT_BUILD_RESOURCE_DIR}")
    target_include_directories(xqt-canvas-tests PRIVATE "${TEST_CONFIG_DIR}")
    gtest_discover_tests(xqt-canvas-tests DISCOVERY_TIMEOUT 30 PROPERTIES LABELS canvas
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
