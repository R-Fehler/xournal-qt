# The source editor's parts without a window (ADR 0010): changes of a source text, languages, colours and marks. The
# editor itself is src/app/qml/SourceEditor.qml, its document src/app/SourceDocument.

# Comparing texts line by line: git's library (qt/3rdparty/xdiff)
file(GLOB _xqt_xdiff CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../3rdparty/xdiff/*.c")
add_library(xqt-xdiff STATIC ${_xqt_xdiff})
target_include_directories(xqt-xdiff SYSTEM PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../3rdparty/xdiff")
set_target_properties(xqt-xdiff PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF POSITION_INDEPENDENT_CODE ON C_STANDARD 99)
if(NOT MSVC)
    target_compile_options(xqt-xdiff PRIVATE -w)
endif()

add_library(xqt-editor STATIC
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceEdit.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceEdit.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceTyping.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceTyping.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceLanguage.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceLanguage.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceCode.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceCode.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/MarkdownLanguage.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/MarkdownLanguage.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceHighlighter.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceHighlighter.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/TextDiff.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/TextDiff.cpp)
target_include_directories(xqt-editor PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src")
target_link_libraries(xqt-editor PUBLIC Qt6::Core Qt6::Gui PRIVATE xqt-markdown xqt-xdiff)
set_target_properties(xqt-editor PROPERTIES AUTOMOC ON)

if(XQT_BUILD_TESTS)
    add_executable(xqt-editor-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/SourceEditTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/SourceTypingTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/SourceCodeTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/TextDiffTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/MarkdownLanguageTest.cpp)
    target_link_libraries(xqt-editor-tests PRIVATE xqt-editor Qt6::Test GTest::gtest)
    gtest_discover_tests(xqt-editor-tests DISCOVERY_TIMEOUT 30 PROPERTIES LABELS editor
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
