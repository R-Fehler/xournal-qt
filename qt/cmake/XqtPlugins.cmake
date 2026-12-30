# JavaScript plugins (qt/src/plugins/README.md, ADR 0008): the host, one QJSEngine per plugin, the API module
# "xournal" over the operations layer. QtQml and QtCore only (no Qt Quick): the CLI can run plugins too.
find_package(Qt6 REQUIRED COMPONENTS Qml)
add_library(xqt-plugins STATIC
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/PluginManifest.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/PluginManifest.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/ImportCheck.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/ImportCheck.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/Watchdog.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/Watchdog.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/CellScript.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/CellScript.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/PluginScript.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/PluginScript.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/PluginHost.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/plugins/PluginHost.cpp)
target_include_directories(xqt-plugins PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src/plugins")
target_link_libraries(xqt-plugins PUBLIC Qt6::Qml xqt-ops)
set_target_properties(xqt-plugins PROPERTIES AUTOMOC ON)
qt_add_resources(xqt-plugins xqt_plugins_api PREFIX /xqt-plugins BASE "${CMAKE_CURRENT_LIST_DIR}/../src/plugins"
    FILES "${CMAKE_CURRENT_LIST_DIR}/../src/plugins/api.js" "${CMAKE_CURRENT_LIST_DIR}/../src/plugins/cell.mjs"
          "${CMAKE_CURRENT_LIST_DIR}/../src/plugins/plot.mjs")
# (the ticks of the axes and the curves of functions: the function plotter's, tested with it)
qt_add_resources(xqt-plugins xqt_plugins_ticks PREFIX /xqt-plugins BASE "${CMAKE_CURRENT_LIST_DIR}/../resources/plugins/function-plotter/lib"
    FILES "${CMAKE_CURRENT_LIST_DIR}/../resources/plugins/function-plotter/lib/ticks.mjs"
          "${CMAKE_CURRENT_LIST_DIR}/../resources/plugins/function-plotter/lib/sample.mjs")
# Bins, logarithmic ticks, the names of colours (each file is only read when a plot needs it)
set(XQT_D3 array color format interpolate scale time time-format)
list(TRANSFORM XQT_D3 REPLACE "(.+)" "${CMAKE_CURRENT_LIST_DIR}/../3rdparty/d3/d3-\\1.js" OUTPUT_VARIABLE XQT_D3_FILES)
qt_add_resources(xqt-plugins xqt_plugins_d3 PREFIX /xqt-plugins/d3 BASE "${CMAKE_CURRENT_LIST_DIR}/../3rdparty/d3" FILES ${XQT_D3_FILES})

# The CLI's "plugin" commands (qt/cli/PluginRun.cpp: plugin commands on documents, without a window)
if(TARGET xournal-qt-cli)
    target_sources(xournal-qt-cli PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../cli/PluginRun.cpp")
    target_link_libraries(xournal-qt-cli PRIVATE xqt-plugins)
    target_compile_definitions(xournal-qt-cli PRIVATE XQT_CLI_PLUGINS)
endif()

# The bundled plugins (qt/resources/plugins/<folder>/): copied into the resource dir as plugins/<folder>/, where the
# host finds them (the build tree's share/xournal-qt for development; installed with it by XqtPackage.cmake; on
# Android in the APK's /xqt-share, copied to the app's data folder at start like the handwriting models)
file(GLOB_RECURSE _xqt_plugin_files CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_LIST_DIR}/../resources/plugins"
    "${CMAKE_CURRENT_LIST_DIR}/../resources/plugins/*")
foreach(_xqt_file ${_xqt_plugin_files})
    configure_file("${CMAKE_CURRENT_LIST_DIR}/../resources/plugins/${_xqt_file}"
        "${XQT_BUILD_RESOURCE_DIR}/plugins/${_xqt_file}" COPYONLY)
endforeach()

if(XQT_BUILD_TESTS)
    add_executable(xqt-plugins-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/plugins/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/plugins/PluginTestSupport.h
        ${CMAKE_CURRENT_LIST_DIR}/../tests/plugins/PluginHostTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/plugins/PlotterTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/plugins/CellScriptTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/plugins/ExamplesTest.cpp)
    target_link_libraries(xqt-plugins-tests PRIVATE xqt-plugins xqt-test-support Qt6::Test GTest::gtest)
    target_include_directories(xqt-plugins-tests PRIVATE "${TEST_CONFIG_DIR}")
    target_compile_definitions(xqt-plugins-tests PRIVATE XQT_BUILD_RESOURCE_DIR="${XQT_BUILD_RESOURCE_DIR}"
        XQT_PLUGINS_SOURCE_DIR="${CMAKE_CURRENT_LIST_DIR}/../resources/plugins")
    gtest_discover_tests(xqt-plugins-tests DISCOVERY_TIMEOUT 30 PROPERTIES LABELS plugins
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
