# libgit2, as the target xqt::libgit2: git without the program git (qt/src/git, qt/docs/features/git.md).
#
# A pinned release, compiled here as a static library on every platform. Needed from the system: zlib.
#  - No HTTPS of its own (so no OpenSSL): the requests go through Qt Network (qt/src/git/GitHttp.cpp), which the app has
#    on every platform with its certificates and proxies.
#  - No SSH, no NTLM, no Kerberos.
# XQT_LIBGIT2_SOURCE_DIR points at an unpacked copy instead of the download (offline builds). XQT_GIT=OFF: the app
# without git.

option(XQT_GIT "Git in the library (libgit2)" ON)
set(XQT_HAVE_GIT OFF)
if(NOT XQT_GIT)
    return()
endif()

set(XQT_LIBGIT2_VERSION 1.9.8)
set(XQT_LIBGIT2_SHA256 392a850a06ae1810364c0bbdf0c7c25c969a0b9191455a44c256b8c65d4fa4ff)
set(XQT_LIBGIT2_URL "https://github.com/libgit2/libgit2/archive/refs/tags/v${XQT_LIBGIT2_VERSION}.tar.gz")

set(XQT_LIBGIT2_SOURCE_DIR "" CACHE PATH "An unpacked libgit2 ${XQT_LIBGIT2_VERSION} source to build instead of downloading it")
if(XQT_LIBGIT2_SOURCE_DIR)
    set(_git2_src "${XQT_LIBGIT2_SOURCE_DIR}")
else()
    set(_git2_src "${CMAKE_BINARY_DIR}/_libgit2/libgit2-${XQT_LIBGIT2_VERSION}")
    if(NOT EXISTS "${_git2_src}/include/git2.h")
        set(_git2_tarball "${CMAKE_BINARY_DIR}/_libgit2/libgit2-${XQT_LIBGIT2_VERSION}.tar.gz")
        message(STATUS "libgit2 ${XQT_LIBGIT2_VERSION}: downloading ${XQT_LIBGIT2_URL}")
        file(DOWNLOAD "${XQT_LIBGIT2_URL}" "${_git2_tarball}" EXPECTED_HASH SHA256=${XQT_LIBGIT2_SHA256} STATUS _git2_status)
        list(GET _git2_status 0 _git2_code)
        if(NOT _git2_code EQUAL 0)
            file(REMOVE "${_git2_tarball}")
            message(FATAL_ERROR "Could not download libgit2 (${_git2_status}). Set XQT_LIBGIT2_SOURCE_DIR to an "
                                "unpacked libgit2-${XQT_LIBGIT2_VERSION}, or XQT_GIT=OFF.")
        endif()
        file(ARCHIVE_EXTRACT INPUT "${_git2_tarball}" DESTINATION "${CMAKE_BINARY_DIR}/_libgit2")
        file(REMOVE "${_git2_tarball}")
    endif()
endif()

function(_xqt_add_libgit2)  # (its options stay in here)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)  # option() leaves what is set here
    set(CMAKE_POLICY_DEFAULT_CMP0126 NEW)
    set(BUILD_SHARED_LIBS OFF)
    set(BUILD_TESTS OFF)
    set(BUILD_CLI OFF)
    set(USE_SSH OFF)
    set(USE_HTTPS OFF)
    set(USE_NTLMCLIENT OFF)
    set(USE_GSSAPI OFF)
    set(USE_SHA1 CollisionDetection)
    set(USE_SHA256 Builtin)
    set(USE_HTTP_PARSER builtin)
    set(REGEX_BACKEND builtin)
    set(STATIC_CRT OFF)
    set(CMAKE_C_STANDARD 99)
    set(CMAKE_C_EXTENSIONS ON)  # (its checks of the system need them: struct stat with nanoseconds)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
    set(CMAKE_AUTOMOC OFF)
    set(CMAKE_MESSAGE_LOG_LEVEL WARNING)
    add_subdirectory("${_git2_src}" "${CMAKE_BINARY_DIR}/_libgit2/build" EXCLUDE_FROM_ALL)
    unset(CMAKE_C_STANDARD CACHE)  # (it sets them for everything)
    unset(CMAKE_C_EXTENSIONS CACHE)
endfunction()
_xqt_add_libgit2()

# Whether a file was changed is told by its hash, for which libgit2 reads a file that goes through a filter (Git LFS: the
# big ones) into memory as a whole. Here it goes through the filter piece by piece instead, as when it is committed. (A
# changed copy of its file in the build folder: the sources stay as they are.)
function(_xqt_hash_by_pieces)
    file(READ "${_git2_src}/src/libgit2/diff_generate.c" text)
    set(was "\t\tint fd = git_futils_open_ro(full_path.ptr);\n\t\tif (fd < 0)\n\t\t\terror = fd;\n")
    string(CONCAT now
        "\t\tgit_str filtered = GIT_STR_INIT;\n"
        "\t\tint fd = fl ? -1 : git_futils_open_ro(full_path.ptr);\n"
        "\t\tif (fl) {\n"
        "\t\t\tif ((error = git_filter_list__apply_to_file(&filtered, fl, diff->base.repo, full_path.ptr)) == 0)\n"
        "\t\t\t\terror = git_odb__hash(out, filtered.ptr, filtered.size, GIT_OBJECT_BLOB, diff->base.opts.oid_type);\n"
        "\t\t\tgit_str_dispose(&filtered);\n"
        "\t\t\tdiff->base.perf.oid_calculations++;\n"
        "\t\t} else if (fd < 0)\n\t\t\terror = fd;\n")
    string(FIND "${text}" "${was}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "libgit2's diff_generate.c is not as it was in ${XQT_LIBGIT2_VERSION}: look at _xqt_hash_by_pieces again.")
    endif()
    string(REPLACE "${was}" "${now}" text "${text}")
    set(copy "${CMAKE_BINARY_DIR}/_libgit2/xqt_diff_generate.c")
    file(CONFIGURE OUTPUT "${copy}" CONTENT "${text}" @ONLY)  # (written only when it is another)
    get_target_property(files libgit2 SOURCES)
    list(FILTER files EXCLUDE REGEX "/diff_generate\\.c$")
    set_property(TARGET libgit2 PROPERTY SOURCES ${files} "${copy}")
endfunction()
_xqt_hash_by_pieces()

add_library(xqt-libgit2 INTERFACE)
target_link_libraries(xqt-libgit2 INTERFACE libgit2package)
target_include_directories(xqt-libgit2 SYSTEM INTERFACE "${_git2_src}/include")
add_library(xqt::libgit2 ALIAS xqt-libgit2)
set(XQT_HAVE_GIT ON)
