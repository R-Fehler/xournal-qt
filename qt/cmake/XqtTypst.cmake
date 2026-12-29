# Typst files (qt/docs/features/typst.md): the interface to what makes their pages, the adapter to the Rust library
# (qt/rust, opened at run time: only its C header is used here), the worker, and Typst as a language of the source editor. The
# library is built apart (qt/scripts/rust-build.sh, or the target xqt-rust below); without it everything builds and
# runs, and the app says that Typst is not available.

add_library(xqt-typst STATIC
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/Typesetter.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstFunctions.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstLibrary.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstLibrary.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstPackages.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstPackages.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/RustTypesetter.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/RustTypesetter.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstInfo.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstInfo.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypesetQueue.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypesetQueue.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstTokens.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstTokens.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstHighlighter.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstHighlighter.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstLanguage.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstLanguage.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstFigures.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TypstFigures.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TextMap.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/typst/TextMap.cpp)
target_include_directories(xqt-typst PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src" "${CMAKE_CURRENT_LIST_DIR}/../rust/include")
target_link_libraries(xqt-typst PUBLIC xqt-editor xoj-util Qt6::Core Qt6::Gui)
set_target_properties(xqt-typst PROPERTIES AUTOMOC ON)

# "cmake --build <dir> --target xqt-rust": the Rust library, next to the app of this build, which finds
# it there. Never part of a normal build (it needs cargo and several minutes).
add_custom_target(xqt-rust
    COMMAND "${CMAKE_CURRENT_LIST_DIR}/../scripts/rust-build.sh" --build-dir "${CMAKE_BINARY_DIR}"
    USES_TERMINAL VERBATIM)

if(XQT_BUILD_TESTS)
    add_executable(xqt-typst-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/typst/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/typst/LibraryTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/typst/RustTypesetterTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/typst/QueueTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/typst/SourceTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/typst/TextMapTest.cpp)
    target_link_libraries(xqt-typst-tests PRIVATE xqt-typst xqt-test-support Qt6::Test GTest::gtest)
    target_compile_definitions(xqt-typst-tests PRIVATE
        XQT_TYPST_DOCUMENTS="${CMAKE_CURRENT_LIST_DIR}/../rust/tests/documents"
        XQT_TYPST_EXAMPLE="${CMAKE_CURRENT_LIST_DIR}/../research/typst/examples/features.typ")
    # A library with another version of the C API, for the tests of the loader
    add_library(xqt-typst-wrong SHARED ${CMAKE_CURRENT_LIST_DIR}/../tests/typst/WrongLibrary.c)
    set_target_properties(xqt-typst-wrong PROPERTIES EXCLUDE_FROM_ALL ON)
    add_dependencies(xqt-typst-tests xqt-typst-wrong)
    target_compile_definitions(xqt-typst-tests PRIVATE XQT_TYPST_WRONG="$<TARGET_FILE:xqt-typst-wrong>")
    gtest_discover_tests(xqt-typst-tests DISCOVERY_TIMEOUT 30 PROPERTIES LABELS typst
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
