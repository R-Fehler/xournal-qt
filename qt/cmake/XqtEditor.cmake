# The source editor's parts without a window (ADR 0010): changes of a source text, languages, colours and marks. The
# editor itself is src/app/qml/SourceEditor.qml, its document src/app/SourceDocument.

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
    ${CMAKE_CURRENT_LIST_DIR}/../src/editor/SourceHighlighter.cpp)
target_include_directories(xqt-editor PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src")
target_link_libraries(xqt-editor PUBLIC Qt6::Core Qt6::Gui PRIVATE xqt-markdown)
set_target_properties(xqt-editor PROPERTIES AUTOMOC ON)

if(XQT_BUILD_TESTS)
    add_executable(xqt-editor-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/SourceEditTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/SourceTypingTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/SourceCodeTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/editor/MarkdownLanguageTest.cpp)
    target_link_libraries(xqt-editor-tests PRIVATE xqt-editor Qt6::Test GTest::gtest)
    gtest_discover_tests(xqt-editor-tests DISCOVERY_TIMEOUT 30 PROPERTIES LABELS editor
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
