# Installation and the .deb package (CPack, as upstream Xournal++: `cmake --build <dir> --target package`).
# See ../packaging/README.md.

set(XQT_PACKAGING_DIR "${CMAKE_CURRENT_LIST_DIR}/../packaging")

install(TARGETS xournal-qt RUNTIME DESTINATION bin)
# Resources: page templates, palettes, icons, the emoji font (found at <prefix>/share/xournal-qt, see AppContext)
install(FILES "${XQT_BUILD_RESOURCE_DIR}/pagetemplates.ini" DESTINATION share/xournal-qt)
install(DIRECTORY "${XQT_BUILD_RESOURCE_DIR}/palettes" "${XQT_BUILD_RESOURCE_DIR}/icons" "${XQT_BUILD_RESOURCE_DIR}/fonts"
    DESTINATION share/xournal-qt)
# The handwriting models that come with the app, each with its LICENCE.md (XqtHwr.cmake; macOS: macos-deploy.sh copies
# share/xournal-qt into Contents/Resources/share/, Windows: the program folder's share/)
# The built-in stickers (XqtSession.cmake; read-only, CC0: their LICENCE.md)
install(DIRECTORY "${XQT_BUILD_RESOURCE_DIR}/stickers" DESTINATION share/xournal-qt)
# The bundled plugins (XqtPlugins.cmake; qt/docs/features/plugins.md)
install(DIRECTORY "${XQT_BUILD_RESOURCE_DIR}/plugins" DESTINATION share/xournal-qt)
if(EXISTS "${XQT_BUILD_RESOURCE_DIR}/hwr-models")
    install(DIRECTORY "${XQT_BUILD_RESOURCE_DIR}/hwr-models" DESTINATION share/xournal-qt)
endif()

# The Rust library for Typst documents, when it was built into the build folder (qt/scripts/rust-build.sh, before
# `cmake --install` or `--target package`; the CI does): where the app looks for it (TypstLibrary.cpp). macOS:
# macos-deploy.sh puts it into the bundle.
if(WIN32)
    install(FILES "${CMAKE_BINARY_DIR}/xqt_rust.dll" DESTINATION bin OPTIONAL)
elseif(NOT APPLE)
    install(FILES "${CMAKE_BINARY_DIR}/libxqt_rust.so" DESTINATION lib/xournal-qt OPTIONAL)
endif()
# Whose work is in it, and the licences
install(FILES "${XQT_PACKAGING_DIR}/copyright" DESTINATION share/doc/xournal-qt)
install(DIRECTORY "${XQT_PACKAGING_DIR}/typst" DESTINATION share/doc/xournal-qt)

# Windows: the program folder (bin/, share/) is what gets zipped, after windeployqt and the MinGW DLLs have been
# added (qt/scripts/windows-deploy.sh, qt/docs/development/windows.md). No desktop files and no .deb there.
if(WIN32)
    if(TARGET xournal-qt-cli)
        install(TARGETS xournal-qt-cli RUNTIME DESTINATION bin)
    endif()
    return()
endif()

# Desktop integration
install(FILES "${XQT_PACKAGING_DIR}/xournal-qt.desktop" DESTINATION share/applications)
install(FILES "${XQT_PACKAGING_DIR}/xournal-qt.xml" DESTINATION share/mime/packages)
install(FILES "${XQT_PACKAGING_DIR}/xournal-qt.svg" DESTINATION share/icons/hicolor/scalable/apps)
# The file type icons under names of our own: the xournalpp package has upstream's names (a second package with the
# same file cannot be installed next to it).
install(FILES "${XOJ_UPSTREAM_DIR}/ui/pixmaps/application-x-xopp.svg"
        DESTINATION share/icons/hicolor/scalable/mimetypes RENAME xournal-qt-application-x-xopp.svg)
install(FILES "${XOJ_UPSTREAM_DIR}/ui/pixmaps/application-x-xojpp.svg"
        DESTINATION share/icons/hicolor/scalable/mimetypes RENAME xournal-qt-application-x-xojpp.svg)
install(FILES "${XQT_PACKAGING_DIR}/xournal-qt-library.desktop" DESTINATION share/kio/servicemenus
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)

# Package
if(NOT CPACK_PACKAGE_CONTACT)
    # The maintainer: whoever builds it (git identity)
    execute_process(COMMAND git config user.name OUTPUT_VARIABLE _name OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND git config user.email OUTPUT_VARIABLE _mail OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(_name AND _mail)
        set(CPACK_PACKAGE_CONTACT "${_name} <${_mail}>")
    else()
        set(CPACK_PACKAGE_CONTACT "xournal-qt")
    endif()
endif()
set(CPACK_GENERATOR "DEB" CACHE STRING "CPack generator")
set(CPACK_PACKAGE_NAME "xournal-qt")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Handwritten notes and PDF annotation (Qt version of Xournal++)")
set(CPACK_PACKAGE_DESCRIPTION
    "Xournal Qt is a Qt 6 frontend for the Xournal++ core: note taking with a pen or stylus, PDF annotation,\n tabs, a document library and a touch-friendly interface. It reads and writes Xournal++ files (.xopp).")
set(CPACK_OUTPUT_FILE_PREFIX packages)
set(CPACK_STRIP_FILES ON)
# Directories 755 whatever the umask of the build (lintian)
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ
    WORLD_EXECUTE)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION "graphics")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/xournalpp/xournalpp")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
# Not found by dpkg-shlibdeps: the QML modules and the SVG icon plugin (KDE neon names | Ubuntu names)
set(CPACK_DEBIAN_PACKAGE_DEPENDS
    "qt6-declarative | qml6-module-qtquick-controls, qt6-declarative | qml6-module-qtquick-dialogs, qt6-declarative | qml6-module-qtquick-layouts, qt6-svg | qt6-svg-plugins")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "qt6-wayland, libsecret-1-0")  # (libsecret: opened at run time, for git logins)
include(CPack)
