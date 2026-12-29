# libqalculate, as the target xqt::qalculate: the engine of the calculator (qt/src/calc).
#
# A pinned release, compiled here as a static library on every platform, so the app calculates the same everywhere (Debian
# 13 has 5.5, Ubuntu 26.04 has 5.9, vcpkg has none). Its own build is autotools; it is a list of C++ files, so they are
# simply compiled. Needed from the system: GMP, MPFR, libxml2.
#  - The definitions (units, functions, constants) are compiled in: no data files beside the app.
#  - DISABLE_INSECURE: without the functions that run programs. No libcurl (exchange rates from the web), no gnuplot, no
#    ICU, no gettext: nothing here goes to the network or starts anything.
# XQT_QALCULATE_SOURCE_DIR points at an unpacked copy instead of the download (offline builds).

set(XQT_QALCULATE_VERSION 5.13.2)
set(XQT_QALCULATE_SHA256 81af6c54018d5cbc9ce4df5a82c3ffb7b195193d72dcabb904f522b69936f3e6)
set(XQT_QALCULATE_URL
    "https://github.com/Qalculate/libqalculate/releases/download/v${XQT_QALCULATE_VERSION}/libqalculate-${XQT_QALCULATE_VERSION}.tar.gz")

find_path(XQT_MPFR_INCLUDE_DIR mpfr.h)
find_library(XQT_MPFR_LIBRARY NAMES mpfr)
find_path(XQT_GMP_INCLUDE_DIR gmp.h)
find_library(XQT_GMP_LIBRARY NAMES gmp)
find_package(LibXml2 QUIET)
if(NOT XQT_MPFR_INCLUDE_DIR OR NOT XQT_MPFR_LIBRARY OR NOT XQT_GMP_INCLUDE_DIR OR NOT XQT_GMP_LIBRARY OR NOT LibXml2_FOUND)
    set(XQT_HAVE_QALCULATE OFF)
    message(STATUS "Calculator: off (needs GMP, MPFR and libxml2 with their headers; Debian / Ubuntu: libmpfr-dev)")
    return()
endif()

set(XQT_QALCULATE_SOURCE_DIR "" CACHE PATH "An unpacked libqalculate ${XQT_QALCULATE_VERSION} source to build instead of downloading it")
if(XQT_QALCULATE_SOURCE_DIR)
    set(_qalc_src "${XQT_QALCULATE_SOURCE_DIR}")
else()
    set(_qalc_src "${CMAKE_BINARY_DIR}/_qalculate/libqalculate-${XQT_QALCULATE_VERSION}")
    if(NOT EXISTS "${_qalc_src}/libqalculate/Calculator.cc")
        set(_qalc_tarball "${CMAKE_BINARY_DIR}/_qalculate/libqalculate-${XQT_QALCULATE_VERSION}.tar.gz")
        message(STATUS "libqalculate ${XQT_QALCULATE_VERSION}: downloading ${XQT_QALCULATE_URL}")
        file(DOWNLOAD "${XQT_QALCULATE_URL}" "${_qalc_tarball}" EXPECTED_HASH SHA256=${XQT_QALCULATE_SHA256} STATUS _qalc_status)
        list(GET _qalc_status 0 _qalc_code)
        if(NOT _qalc_code EQUAL 0)
            file(REMOVE "${_qalc_tarball}")
            message(FATAL_ERROR "Could not download libqalculate (${_qalc_status}). Set XQT_QALCULATE_SOURCE_DIR to an "
                                "unpacked libqalculate-${XQT_QALCULATE_VERSION}.")
        endif()
        file(ARCHIVE_EXTRACT INPUT "${_qalc_tarball}" DESTINATION "${CMAKE_BINARY_DIR}/_qalculate")
        file(REMOVE "${_qalc_tarball}")
    endif()
endif()

set(_qalc_gen "${CMAKE_CURRENT_BINARY_DIR}/qalculate")
file(CONFIGURE OUTPUT "${_qalc_gen}/config.h" CONTENT "/* xournal-qt: XqtQalculate.cmake */
#pragma once
#define COMPILED_DEFINITIONS 1
#define DISABLE_INSECURE 1
#define HAVE_PTHREADS 1
#define HAVE_UNORDERED_MAP 1
#define PACKAGE \"libqalculate\"
#define GETTEXT_PACKAGE \"libqalculate\"
#define PACKAGE_VERSION \"${XQT_QALCULATE_VERSION}\"
#define VERSION \"${XQT_QALCULATE_VERSION}\"
#define PACKAGE_LOCALE_DIR \"\"
#ifdef __ANDROID__  /* (no way to kill a thread there; the engine never uses it: CalcEngine.cpp) */
#define PTHREAD_CANCEL_ENABLE 0
#define PTHREAD_CANCEL_ASYNCHRONOUS 0
#define pthread_setcancelstate(state, old) 0
#define pthread_setcanceltype(type, old) 0
#define pthread_cancel(thread) 1
#endif
")
set(_qalc_definitions)
foreach(d currencies.xml.in datasets.xml.in elements.xml.in eurofxref-daily.xml functions.xml.in planets.xml.in
          prefixes.xml.in units.xml.in variables.xml.in rates.json)
    string(REGEX REPLACE "\\.in$" "" _name "${d}")
    string(MAKE_C_IDENTIFIER "${_name}" _name)
    set(_out "${_qalc_gen}/${_name}.c")
    if(NOT EXISTS "${_out}" OR "${_qalc_src}/data/${d}" IS_NEWER_THAN "${_out}")
        file(READ "${_qalc_src}/data/${d}" _hex HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
        file(WRITE "${_out}" "/* Generated from libqalculate's data/${d} by XqtQalculate.cmake: do not edit. */\n"
            "static const unsigned char data[] = {\n${_bytes}0x00};\nconst char* ${_name} = (const char*)data;\n")
    endif()
    list(APPEND _qalc_definitions "${_out}")
endforeach()

file(GLOB _qalc_sources CONFIGURE_DEPENDS "${_qalc_src}/libqalculate/*.cc")
add_library(xqt-qalculate STATIC ${_qalc_sources} ${_qalc_definitions})
add_library(xqt::qalculate ALIAS xqt-qalculate)
target_include_directories(xqt-qalculate PRIVATE "${_qalc_gen}")
target_include_directories(xqt-qalculate SYSTEM PUBLIC "${_qalc_src}" "${XQT_MPFR_INCLUDE_DIR}" "${XQT_GMP_INCLUDE_DIR}")
target_compile_definitions(xqt-qalculate PRIVATE HAVE_CONFIG_H PACKAGE_DATA_DIR="")
find_package(Threads REQUIRED)
target_link_libraries(xqt-qalculate PUBLIC LibXml2::LibXml2 "${XQT_MPFR_LIBRARY}" "${XQT_GMP_LIBRARY}" Threads::Threads)
if(WIN32)
    target_link_libraries(xqt-qalculate PUBLIC bcrypt)
endif()
set_target_properties(xqt-qalculate PROPERTIES CXX_STANDARD 17 CXX_EXTENSIONS ON AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
    POSITION_INDEPENDENT_CODE ON)
target_compile_options(xqt-qalculate PRIVATE -w)  # (third-party code: its warnings are not ours)
set(XQT_HAVE_QALCULATE ON)
message(STATUS "Calculator: libqalculate ${XQT_QALCULATE_VERSION} (built here, static)")
