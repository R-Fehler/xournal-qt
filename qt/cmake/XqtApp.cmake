# The xournal-qt application: Qt Quick UI + document canvas.

# Tool bar icons: upstream Xournal++'s Lucide icon theme.
file(GLOB XQT_UPSTREAM_ICONS "${XOJ_UPSTREAM_DIR}/ui/iconsLucide-light/hicolor/scalable/actions/*.svg")
file(COPY ${XQT_UPSTREAM_ICONS} DESTINATION "${XQT_BUILD_RESOURCE_DIR}/icons")
file(GLOB XQT_OWN_ICONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../resources/icons/*.svg")
file(COPY ${XQT_OWN_ICONS} DESTINATION "${XQT_BUILD_RESOURCE_DIR}/icons")
# The program icon (window icon when not installed)
file(COPY "${CMAKE_CURRENT_LIST_DIR}/../packaging/xournal-qt.svg" DESTINATION "${XQT_BUILD_RESOURCE_DIR}/icons")

# Qt Quick canvas item (library, so that tests can use it)
add_library(xqt-quick STATIC
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/DocumentCanvasItem.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/DocumentCanvasItem.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/TouchGestures.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/TouchGestures.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/FlickableGlide.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/FlickableGlide.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/TouchAxisLock.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/TouchAxisLock.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/AdaptiveLayout.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/AdaptiveLayout.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/InputLog.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/InputLog.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/FormulaItem.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/FormulaItem.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/EmojiNames.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/EmojiNames.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/DarkTileMaterial.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/quick/DarkTileMaterial.cpp)
target_include_directories(xqt-quick PUBLIC ${CMAKE_CURRENT_LIST_DIR}/../src/quick)
target_link_libraries(xqt-quick PUBLIC Qt6::Quick Qt6::Qml xqt-canvas)
# Dark pages on the GPU (qt/docs/features/dark-pages.md): the tiles' shader, compiled by Qt Shader Tools. Without them
# the canvas turns the tiles dark on the CPU (as on the software renderer).
find_package(Qt6 QUIET OPTIONAL_COMPONENTS ShaderTools)
if(TARGET Qt6::ShaderTools)
    qt_add_shaders(xqt-quick "xqt_dark_shaders" BATCHABLE PREFIX "/xqt-shaders" BASE "${CMAKE_CURRENT_LIST_DIR}/../src/quick/shaders"
        FILES "${CMAKE_CURRENT_LIST_DIR}/../src/quick/shaders/darktile.vert"
              "${CMAKE_CURRENT_LIST_DIR}/../src/quick/shaders/darktile.frag")
    target_compile_definitions(xqt-quick PRIVATE XQT_DARK_SHADER)
else()
    message(STATUS "Qt Shader Tools not found: dark pages are drawn on the CPU")
endif()
set_target_properties(xqt-quick PROPERTIES AUTOMOC ON)

# Application shell: tabs, single instance
add_library(xqt-shell STATIC
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/TabManager.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/TabManager.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ReferenceMode.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ReferenceMode.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/CanvasActions.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/CanvasActions.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PresenterConsole.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PresenterConsole.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SingleInstance.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SingleInstance.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/AsyncImage.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/AsyncImage.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ImageMemory.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ImageMemory.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ImageWorkers.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ImageWorkers.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SessionRegistry.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SessionRegistry.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Thumbnails.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Thumbnails.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PageSketches.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PageSketches.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PagesModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PagesModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PageFilterModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PageFilterModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PageClipboard.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PageClipboard.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Stickers.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Stickers.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SettingsModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SettingsModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ColorPalettes.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ColorPalettes.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ToolboxModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ToolboxModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SessionRecovery.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SessionRecovery.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/DocumentFiles.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/DocumentFiles.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ContentFiles.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ContentFiles.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SyncConflicts.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SyncConflicts.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/GridSelection.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryCache.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryCache.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/InkTextStore.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/InkTextStore.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryInkJob.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryInkJob.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ModelDownload.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ModelDownload.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/EditorSettings.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/EditorSettings.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/HandwritingSettings.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/HandwritingSettings.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Library.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Library.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/FileStamps.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/FileStamps.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryIndex.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryIndexEntry.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryIndex.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryIndexPacks.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryIndexRead.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryIndexSearch.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryIndexQueries.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryArchive.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryArchive.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryShare.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryShare.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryUnzip.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryUnzip.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ZipFile.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ZipFile.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryMigration.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryMigration.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ShortcutsModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/ShortcutsModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LayersModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LayersModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryBookmarks.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryBookmarks.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Todos.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Todos.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/TodoLists.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/TodoLists.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/TodoListsModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/MemosModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/MemosModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/TodoListsModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryTodos.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryTodos.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryCounts.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryCounts.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryTree.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/RowListModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Paths.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryTree.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/QuickSwitch.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/QuickSwitch.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryTags.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LibraryTags.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/TodoCalendar.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/TodoCalendar.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/DocumentChapters.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/DocumentChapters.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/DocumentLinks.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/DocumentLinks.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LinkSuggestions.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LinkSuggestions.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/WikiFiles.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/WikiFiles.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LinkRewrite.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LinkRewrite.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/OutlineModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/OutlineModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Annotations.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Annotations.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/AnnotationsModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/AnnotationsModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/VersionsModel.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/VersionsModel.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/VersionCompare.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/VersionCompare.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/HitPages.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/HitPages.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/MdSnippets.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/MdSnippets.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/DocumentCovers.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/DocumentCovers.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/JsonFile.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/JsonFile.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/DocumentPlaces.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/DocumentPlaces.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/RecentFiles.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/RecentFiles.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SystemApps.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/SystemApps.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LocalUrl.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/LocalUrl.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PdfPrinting.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/PdfPrinting.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Citations.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/Citations.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/NetFetch.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/shell/NetFetch.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppController.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppController.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppServices.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppServices.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/OpenDocuments.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/OpenDocuments.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/BackgroundJobs.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/BackgroundJobs.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/CurrentDocument.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/CurrentDocument.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/WindowContext.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/WindowContext.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppTextFiles.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppQuickNote.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppQuickSwitch.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppLinks.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppSnip.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppInkCopy.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppStickers.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppTodos.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppTags.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppAddPage.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppAdopt.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppEncryption.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppShareZip.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppToolbox.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppPaper.cpp

    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AudioControl.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AudioControl.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/TypstControl.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/TypstControl.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/TypstDocument.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/TypstDocument.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/TypstReviews.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/TypstReviews.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/SourceDocument.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/SourceDocument.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/SourceChanges.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/SourceChanges.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/ChangeRows.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/ChangeRows.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/ChangeTicks.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/ChangeTicks.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/MarkdownSource.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/MarkdownSource.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/CellsControl.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/CellSuggestions.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/CellsControl.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/CellsStale.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/SourceLanguages.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/SourceLanguages.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/SourceControl.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/SourceControl.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/LineGutter.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/LineGutter.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/SourceBackdrop.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/SourceBackdrop.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/TimelineControl.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/TimelineControl.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/ActiveCollection.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/ActiveCollection.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/CollectControl.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/CollectControl.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/PagePictures.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/PagePictures.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/PluginControl.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/PluginControl.cpp

    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppTemplates.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppPageFiles.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppRename.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppBookmarks.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppAnnotations.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppMarkdownFormat.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppReplace.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppMarkdownImages.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppOpenedCopies.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppHelp.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/AppGit.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/EngineSetup.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/EngineSetup.cpp)
target_include_directories(xqt-shell PUBLIC ${CMAKE_CURRENT_LIST_DIR}/../src ${CMAKE_CURRENT_LIST_DIR}/../src/app)
target_link_libraries(xqt-shell PUBLIC Qt6::Network Qt6::PrintSupport Qt6::Widgets Qt6::Quick xqt-canvas xqt-hwr
    xqt-plugins xqt-editor xqt-typst)
if(TARGET xqt-calc)
    target_link_libraries(xqt-shell PUBLIC xqt-calc)
    target_compile_definitions(xqt-shell PRIVATE XQT_HAVE_CALCULATOR)
endif()
if(TARGET xqt-git)
    target_sources(xqt-shell PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../src/app/GitControl.h
        ${CMAKE_CURRENT_LIST_DIR}/../src/app/GitControl.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../src/app/LoginStore.h
        ${CMAKE_CURRENT_LIST_DIR}/../src/app/LoginStore.cpp)
    target_link_libraries(xqt-shell PUBLIC xqt-git)
    target_compile_definitions(xqt-shell PUBLIC XQT_HAVE_GIT)
    if(TARGET xqt-keychain)
        target_link_libraries(xqt-shell PRIVATE xqt-keychain)
        target_compile_definitions(xqt-shell PRIVATE XQT_HAVE_KEYCHAIN)
    endif()
endif()
set_target_properties(xqt-shell PROPERTIES AUTOMOC ON)
# The color palettes of the color chooser (qt/resources/palettes/README.md): :/xqt-palettes/palettes.json
qt_add_resources(xqt-shell xqt_palettes PREFIX /xqt-palettes BASE "${CMAKE_CURRENT_LIST_DIR}/../resources/palettes"
    FILES "${CMAKE_CURRENT_LIST_DIR}/../resources/palettes/palettes.json")

# Help (qt/docs/features/onboarding.md): the tutorial's Markdown, a finished tutorial.pdf if the author ships one, and
# the pictures the text links to, compiled in as :/xqt-help/…
set(XQT_HELP_DIR "${CMAKE_CURRENT_LIST_DIR}/../resources/help")
file(GLOB_RECURSE XQT_HELP_PICTURES CONFIGURE_DEPENDS RELATIVE "${XQT_HELP_DIR}" "${XQT_HELP_DIR}/tutorial.assets/*")
file(GLOB XQT_HELP_PDF CONFIGURE_DEPENDS RELATIVE "${XQT_HELP_DIR}" "${XQT_HELP_DIR}/tutorial.pdf")
set(XQT_HELP_FILES tutorial.md ${XQT_HELP_PDF} ${XQT_HELP_PICTURES})
list(TRANSFORM XQT_HELP_FILES PREPEND "${XQT_HELP_DIR}/")
qt_add_resources(xqt-shell xqt_help PREFIX /xqt-help BASE "${XQT_HELP_DIR}" FILES ${XQT_HELP_FILES})
# "Show in file manager" on Linux: org.freedesktop.FileManager1 over D-Bus, when Qt has D-Bus (not on Android; Qt
# on Windows and macOS has D-Bus too, but the file manager is reached another way there, see SystemApps.cpp)
if(TARGET Qt6::DBus AND NOT ANDROID AND NOT WIN32 AND NOT APPLE)
    target_link_libraries(xqt-shell PUBLIC Qt6::DBus)
    target_compile_definitions(xqt-shell PRIVATE XQT_HAVE_DBUS)
endif()

# The QML UI as a static QML module (XournalQt), used by the app and by the UI tests.
set(XQT_QML_FILES
    src/app/qml/Main.qml
    # (the window's state objects: win.insets, win.modes, win.layout)
    src/app/qml/WindowInsets.qml
    src/app/qml/ViewModes.qml
    src/app/qml/ChromeLayout.qml
    # (the parts of the window, each instantiated once in Main.qml)
    src/app/qml/SaveFlow.qml
    src/app/qml/WindowActions.qml
    src/app/qml/ShareFlow.qml
    src/app/qml/ExportFlow.qml
    src/app/qml/ProtectionDialogs.qml
    src/app/qml/DocumentNotices.qml
    src/app/qml/StartupFlow.qml
    src/app/qml/VersionMessageDialog.qml
    src/app/qml/LinkPopup.qml
    src/app/qml/ViewPill.qml
    src/app/qml/ShownFileNote.qml
    src/app/qml/NavPill.qml
    src/app/qml/DockPills.qml
    src/app/qml/DocModeButton.qml
    src/app/qml/OptionsMark.qml
    src/app/qml/TabDragHint.qml
    src/app/qml/SourceDivider.qml
    src/app/qml/TypstPanel.qml
    src/app/qml/TextPanel.qml
    src/app/qml/PanelEdge.qml
    src/app/qml/SourceEditor.qml
    src/app/qml/ChangesView.qml
    src/app/qml/GitSheet.qml
    src/app/qml/GitFileRow.qml
    src/app/qml/GitChanges.qml
    src/app/qml/GitHistory.qml
    src/app/qml/GitCommit.qml
    src/app/qml/GitCompare.qml
    src/app/qml/GitConflict.qml
    src/app/qml/GitDialogs.qml
    src/app/qml/ChangePeek.qml
    src/app/qml/ChangeLine.qml
    src/app/qml/SourceViewButton.qml
    src/app/qml/SignatureHint.qml
    src/app/qml/CodeSuggestionRow.qml
    src/app/qml/TypstEditor.qml
    src/app/qml/TypstReviewList.qml
    src/app/qml/TypstMessages.qml
    src/app/qml/TypstPages.qml
    src/app/qml/TypstReviewStrip.qml
    src/app/qml/SidebarArrow.qml
    src/app/qml/SidebarEdge.qml
    src/app/qml/SidebarScrim.qml
    src/app/qml/FullScreenTabs.qml
    src/app/qml/TabToast.qml
    src/app/qml/PresentPageIndicator.qml
    src/app/qml/ZenDot.qml
    src/app/qml/ZenPill.qml
    src/app/qml/ReadingFields.qml
    src/app/qml/ReadOnlyNote.qml
    src/app/qml/ToolbarToggle.qml
    src/app/qml/ToolbarShow.qml
    src/app/qml/AppButtons.qml
    src/app/qml/MoreMenu.qml
    src/app/qml/ToolboxMenus.qml
    src/app/qml/WindowShortcuts.qml
    src/app/qml/IconButton.qml
    src/app/qml/RecordButton.qml
    src/app/qml/RecordingPill.qml
    src/app/qml/PlaybackPill.qml
    src/app/qml/TimelineBar.qml
    src/app/qml/RecordingsDialog.qml
    src/app/qml/MicrophoneDialog.qml
    src/app/qml/LeaveAppDialog.qml
    src/app/qml/AdaptiveDialog.qml
    src/app/qml/InlineRename.qml
    src/app/qml/RenameDialog.qml
    src/app/qml/RenameGestures.qml
    src/app/qml/TabStrip.qml
    src/app/qml/PageSidebar.qml
    src/app/qml/SettingsPage.qml
    # (the settings' rows and sections, instantiated in SettingsPage.qml)
    src/app/qml/SettingsSectionTitle.qml
    src/app/qml/SettingsHint.qml
    src/app/qml/SettingsSwitchRow.qml
    src/app/qml/SettingsSliderRow.qml
    src/app/qml/SettingsComboRow.qml
    src/app/qml/SettingsPen.qml
    src/app/qml/SettingsTouch.qml
    src/app/qml/SettingsStabilizer.qml
    src/app/qml/SettingsDocuments.qml
    src/app/qml/SettingsDisplay.qml
    src/app/qml/SettingsSearch.qml
    src/app/qml/SettingsNewPages.qml
    src/app/qml/SettingsStorage.qml
    src/app/qml/SettingsShortcuts.qml
    src/app/qml/ShortcutList.qml
    src/app/qml/SettingsPlugins.qml
    src/app/qml/SettingsHelp.qml
    src/app/qml/SettingsMarkdown.qml
    src/app/qml/SettingsEditor.qml
    src/app/qml/ModelLicenceDialog.qml
    src/app/qml/TabOverview.qml
    src/app/qml/SearchBar.qml
    src/app/qml/PageGrid.qml
    src/app/qml/HitBadge.qml
    src/app/qml/SearchFilterChip.qml
    src/app/qml/TouchpadMomentum.qml
    src/app/qml/PageDragOverlay.qml
    src/app/qml/PageArea.qml
    src/app/qml/PageMenu.qml
    src/app/qml/PageKeys.qml
    src/app/qml/Snackbar.qml
    src/app/qml/SelectionMark.qml
    src/app/qml/HomeView.qml
    # (the parts of HomeView.qml, each instantiated once there)
    src/app/qml/HomeSelectionBar.qml
    src/app/qml/HomeHeader.qml
    src/app/qml/LibrarySwitch.qml
    src/app/qml/LibrarySidebar.qml
    src/app/qml/LibraryDrawer.qml
    src/app/qml/LibraryMenu.qml
    src/app/qml/QuickSwitcher.qml
    src/app/qml/LibraryShowMenu.qml
    src/app/qml/LibrarySortMenu.qml
    src/app/qml/LibraryCrumbs.qml
    src/app/qml/LibrarySearchField.qml
    src/app/qml/LibraryGridPage.qml
    src/app/qml/RecentGridPage.qml
    src/app/qml/DocumentGrid.qml
    src/app/qml/HomeSelectionActions.qml
    src/app/qml/MoveDragOverlay.qml
    src/app/qml/LibraryItemMenu.qml
    src/app/qml/LibraryDialogs.qml
    src/app/qml/LibraryArchive.qml
    src/app/qml/LibraryImport.qml
    src/app/qml/ShareZipDialog.qml
    src/app/qml/OpenZipDialog.qml
    src/app/qml/OpenedFileDialogs.qml
    src/app/qml/FolderChooser.qml
    src/app/qml/DocumentCard.qml
    src/app/qml/BookmarksView.qml
    src/app/qml/TodosView.qml
    src/app/qml/MemosView.qml
    src/app/qml/LinkChip.qml
    src/app/qml/FolderOnlyChip.qml
    src/app/qml/EmptyPage.qml
    src/app/qml/InlineField.qml
    src/app/qml/TodoLists.qml
    src/app/qml/DocumentTodos.qml
    src/app/qml/DueLabel.qml
    src/app/qml/TagsView.qml
    src/app/qml/TagsDialog.qml
    src/app/qml/BookmarkDialog.qml
    src/app/qml/NewDocumentDialog.qml
    src/app/qml/NewTile.qml
    src/app/qml/DocumentModeCards.qml
    src/app/qml/DocumentModeDialog.qml
    src/app/qml/IntroDialog.qml
    src/app/qml/BackgroundPreview.qml
    src/app/qml/HighlightColors.qml
    src/app/qml/BackgroundChooser.qml
    src/app/qml/PaperSwatches.qml
    src/app/qml/InsertPagesDialog.qml
    src/app/qml/NoteSpaceDialog.qml
    src/app/qml/PageSizeDialog.qml
    src/app/qml/ContentsOverview.qml
    src/app/qml/HeadingsBox.qml
    # (the calculator, qt/docs/features/calculator.md)
    src/app/qml/CalculatorPanel.qml
    src/app/qml/CellPill.qml
    src/app/qml/CellStaleMarks.qml
    src/app/qml/StaleCellsDialog.qml
    src/app/qml/CellAlongDialog.qml
    src/app/qml/CalculatorCopyMenu.qml
    src/app/qml/CalculatorPro.qml
    src/app/qml/CalculatorDefined.qml
    src/app/qml/CalculatorKey.qml
    src/app/qml/CalculatorScrollBar.qml
    src/app/qml/CalculatorState.qml
    src/app/qml/OutlineList.qml
    src/app/qml/AnnotationList.qml
    src/app/qml/HistoryPanel.qml
    src/app/qml/MarkdownPanel.qml
    src/app/qml/EmojiSuggestions.qml
    src/app/qml/EmojiPicker.qml
    src/app/qml/AppendPages.qml
    src/app/qml/PageJump.qml
    src/app/qml/BackgroundDialog.qml
    src/app/qml/ChapterDialog.qml
    src/app/qml/CommentPill.qml
    src/app/qml/SendButton.qml
    src/app/qml/SendMenu.qml
    src/app/qml/CollectionTab.qml
    src/app/qml/ContextPill.qml
    src/app/qml/PdfTextHandles.qml
    src/app/qml/PictureEditDialog.qml
    src/app/qml/PictureMenu.qml
    src/app/qml/GeometryPill.qml
    src/app/qml/CurtainPill.qml
    src/app/qml/PrintDialog.qml
    src/app/qml/ShortcutSheet.qml
    src/app/qml/LayerList.qml
    src/app/qml/PagePicture.qml
    src/app/qml/AudienceWindow.qml
    src/app/qml/PresenterPill.qml
    src/app/qml/Hairline.qml
    src/app/qml/RaceWatch.qml
    src/app/qml/FuzzyToggle.qml
    src/app/qml/FuzzyHelp.qml
    src/app/qml/Fuzzy.js
    src/app/qml/DevicePixels.js
    src/app/qml/ReferenceSplit.qml
    src/app/qml/CanvasScrollBars.qml
    src/app/qml/LinkStatusLine.qml
    src/app/qml/PdfTextPill.qml
    src/app/qml/NotePill.qml
    src/app/qml/SelectionPill.qml
    src/app/qml/InkTextToast.qml
    src/app/qml/Popups.js
    src/app/qml/AudioText.js
    src/app/qml/AudioMark.qml
    src/app/qml/RecordingList.qml
    src/app/qml/AddPageMenu.qml
    src/app/qml/AdaptiveMenu.qml
    src/app/qml/AdaptiveMenuItem.qml
    src/app/qml/MenuSheet.qml
    src/app/qml/MenuSheetHandle.qml
    src/app/qml/ToolGroups.qml
    src/app/qml/ToolCycleButton.qml
    src/app/qml/MarkdownFormatBar.qml
    src/app/qml/MarkdownTableEditor.qml
    src/app/qml/MarkdownTextStyle.qml
    src/app/qml/LookUpMenu.qml
    src/app/qml/WebConfirm.qml
    src/app/qml/WebImageConfirm.qml
    src/app/qml/UnusedImagesDialog.qml
    src/app/qml/FindPaperSheet.qml
    src/app/qml/ArxivSheet.qml
    src/app/qml/PhoneAppBar.qml
    src/app/qml/PhoneDock.qml
    src/app/qml/StickerButton.qml
    src/app/qml/StickerPicker.qml
    src/app/qml/StickerSaveDialog.qml
    src/app/qml/LineStyles.js
    src/app/qml/Toolbox.qml
    src/app/qml/ToolEntryButton.qml
    src/app/qml/ToolEntryEditor.qml
    src/app/qml/TemplateSaveDialog.qml
    src/app/qml/PageFiles.qml
    # (plugins: qt/docs/features/plugins.md)
    src/app/qml/PluginFields.qml
    src/app/qml/PluginDialogs.qml
    src/app/qml/PluginLiveDialog.qml
    src/app/qml/PluginFrame.qml
    src/app/qml/PluginCommandItem.qml)
foreach(f ${XQT_QML_FILES})
    get_filename_component(alias ${f} NAME)
    set_source_files_properties(${f} PROPERTIES QT_RESOURCE_ALIAS ${alias})
endforeach()
qt_add_library(xqt-ui STATIC)
# (XQT_FAST_DEV: the QML is loaded from its source in the resources, not compiled ahead of time)
set(_xqt_qml_nocachegen)
if(XQT_FAST_DEV)
    set(_xqt_qml_nocachegen NO_CACHEGEN)
endif()
qt_add_qml_module(xqt-ui
    URI XournalQt
    VERSION 1.0
    # Not next to the executables: a qmldir there would be found before the one in the resources.
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/XournalQt"
    QML_FILES ${XQT_QML_FILES}
    ${_xqt_qml_nocachegen}
)
target_link_libraries(xqt-ui PRIVATE Qt6::Quick Qt6::QuickControls2)

qt_add_executable(xournal-qt
    ${CMAKE_CURRENT_LIST_DIR}/../src/app/main.cpp
)
target_include_directories(xournal-qt PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../src/app)
target_link_libraries(xournal-qt PRIVATE Qt6::Widgets Qt6::Quick Qt6::QuickControls2 xqt-quick xqt-shell xqt-uiplugin)
target_compile_definitions(xournal-qt PRIVATE XQT_VERSION="${PROJECT_VERSION}")
set_target_properties(xournal-qt PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
if(WIN32)
    # A GUI program (no console window), and what it sets up before the core starts (qt/docs/development/windows.md).
    set_target_properties(xournal-qt PROPERTIES WIN32_EXECUTABLE TRUE)
    target_sources(xournal-qt PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../src/app/WindowsSetup.h
        ${CMAKE_CURRENT_LIST_DIR}/../src/app/WindowsSetup.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../src/app/WindowsFonts.h
        ${CMAKE_CURRENT_LIST_DIR}/../src/app/WindowsFonts.cpp)
    # The program and document icons and the version Explorer shows (qt/packaging/windows/xournal-qt.rc.in; the
    # installer's file types use the icons by position)
    enable_language(RC)
    get_filename_component(XQT_WINDOWS_PACKAGING_DIR "${CMAKE_CURRENT_LIST_DIR}/../packaging/windows" ABSOLUTE)
    configure_file("${XQT_WINDOWS_PACKAGING_DIR}/xournal-qt.rc.in" "${CMAKE_BINARY_DIR}/xournal-qt.rc" @ONLY)
    target_sources(xournal-qt PRIVATE "${CMAKE_BINARY_DIR}/xournal-qt.rc")
endif()

if(XQT_BUILD_TESTS)
    add_executable(xqt-quick-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/CanvasItemInputTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/BigPageTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/TouchAxisLockTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/CanvasItemRenderTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/GeometryToolTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/CurtainCanvasTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/ReferenceCanvasTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/FractionalScaleTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/CanvasRotationItemTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/quick/DarkPagesCanvasTest.cpp)
    # Qt 6.10 and newer import the private modules only when asked for them
    if(Qt6_VERSION VERSION_GREATER_EQUAL 6.10)
        find_package(Qt6 ${Qt6_VERSION} REQUIRED COMPONENTS GuiPrivate)
    endif()
    target_link_libraries(xqt-quick-tests PRIVATE xqt-quick xqt-test-support Qt6::QuickControls2 Qt6::GuiPrivate
        Qt6::Test GTest::gtest)
    target_compile_definitions(xqt-quick-tests PRIVATE XQT_BUILD_RESOURCE_DIR="${XQT_BUILD_RESOURCE_DIR}")
    gtest_discover_tests(xqt-quick-tests DISCOVERY_TIMEOUT 30 PROPERTIES LABELS quick
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    # The canvas on a screen at 125 % and at 166.7 % (a scale GNOME offers; its pictures' pixels are not whole there)
    add_test(NAME FractionalScaleCanvas.quick@125 COMMAND xqt-quick-tests --gtest_filter=FractionalScaleCanvas.*)
    set_tests_properties(FractionalScaleCanvas.quick@125 PROPERTIES LABELS quick
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1.25")
    add_test(NAME FractionalScaleCanvas.quick@167 COMMAND xqt-quick-tests --gtest_filter=FractionalScaleCanvas.*)
    set_tests_properties(FractionalScaleCanvas.quick@167 PROPERTIES LABELS quick
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1.6666667")

    # Dark pages drawn by their shader (qt/docs/features/dark-pages.md): OpenGL through Mesa's llvmpipe under Xvfb, where there is one
    find_program(XQT_XVFB_RUN xvfb-run)
    if(XQT_XVFB_RUN AND TARGET Qt6::ShaderTools)
        add_test(NAME DarkPagesCanvas.quick@gl COMMAND ${XQT_XVFB_RUN} -a $<TARGET_FILE:xqt-quick-tests>
            -platform offscreen:enable_glx --gtest_filter=DarkPagesCanvas.*)
        set_tests_properties(DarkPagesCanvas.quick@gl PROPERTIES LABELS quick
            ENVIRONMENT "QT_QUICK_BACKEND=rhi;QSG_RHI_BACKEND=opengl;XQT_EXPECT_GPU=1")
    endif()

    # The real window (Main.qml) with an AppController, off-screen: shortcuts, sheets, tab overview.
    add_executable(xqt-ui-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/UiFixture.h
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/UiFixture.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/QmlApiTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/SidebarTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/CollectUiTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/QuickSwitcherTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/MainWindowTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/EscapeKeysTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/ReferenceWindowTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/PresenterViewTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/DocumentLinksTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/SnipTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/CopyToolsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/LibraryHandwritingTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/QuickNoteTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/StickerToolTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/TodosTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/MemosTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/TagsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/ToolboxTest.cpp

        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/AudioUiTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/SourceEditorTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/TextChangesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/TypstUiTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/TimelineUiTest.cpp

        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/TemplateToolTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/PageFilesUiTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/DarkPagesUiTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/AnnotationsPanelTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/VersionHistoryTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/PdfPasswordTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/CitationsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/PluginsUiTest.cpp
        $<$<TARGET_EXISTS:xqt-calc>:${CMAKE_CURRENT_LIST_DIR}/../tests/ui/CalculatorUiTest.cpp>
        $<$<TARGET_EXISTS:xqt-calc>:${CMAKE_CURRENT_LIST_DIR}/../tests/ui/CalcCellsUiTest.cpp>
        $<$<TARGET_EXISTS:xqt-git>:${CMAKE_CURRENT_LIST_DIR}/../tests/ui/GitUiTest.cpp>
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/LayoutWalk.h
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/LayoutWalk.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/AddPageTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/OpenedFilesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/AdaptiveAuditTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/AdaptiveLayoutTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/ui/FractionalScaleTest.cpp)
    target_link_libraries(xqt-ui-tests PRIVATE xqt-quick xqt-shell xqt-test-support xqt-uiplugin Qt6::QuickControls2
        Qt6::Test GTest::gtest)
    target_compile_definitions(xqt-ui-tests PRIVATE XQT_BUILD_RESOURCE_DIR="${XQT_BUILD_RESOURCE_DIR}"
        XQT_GIT_SERVER="${CMAKE_CURRENT_LIST_DIR}/../tests/git/server.py"
        XQT_QML_SOURCE_DIR="${CMAKE_CURRENT_LIST_DIR}/../src/app/qml"
        XQT_UI_TEST_QML_CACHE="${CMAKE_BINARY_DIR}/ui-tests-qmlcache"
        XQT_TYPST_DOCUMENTS="${CMAKE_CURRENT_LIST_DIR}/../rust/tests/documents")
    target_include_directories(xqt-ui-tests PRIVATE "${TEST_CONFIG_DIR}")
    gtest_discover_tests(xqt-ui-tests DISCOVERY_TIMEOUT 30 PROPERTIES LABELS ui
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    # The same window on a screen at 150 % (qt/docs/features/hidpi.md): Qt's own scale factor, as on Wayland, X11 and
    # Windows. (A screen big enough for the desktop layout: the default off-screen one, 800 x 600 pixels, is 533 x 400
    # at 150 %.)
    add_test(NAME FractionalScale.ui@150 COMMAND xqt-ui-tests --gtest_filter=FractionalScale.*)
    set_tests_properties(FractionalScale.ui@150 PROPERTIES LABELS ui ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_LIST_DIR}/../tests/ui/offscreen-hidpi.json;QT_SCALE_FACTOR=1.5")
    # Reading on a phone (qt/docs/features/toolbox.md, "Reading"): full screen on a phone's screen stays a phone
    add_test(NAME ReadingPhone.ui@phone COMMAND xqt-ui-tests --gtest_filter=ReadingPhoneTest.*)
    set_tests_properties(ReadingPhone.ui@phone PROPERTIES LABELS ui ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_LIST_DIR}/../tests/ui/offscreen-phone.json")
    # The replay's play bar on a phone (qt/docs/features/timeline.md, "The play bar"): touch-sized, above the navigation
    # bar
    add_test(NAME TimelinePhone.ui@phone COMMAND xqt-ui-tests --gtest_filter=TimelinePhoneTest.*)
    set_tests_properties(TimelinePhone.ui@phone PROPERTIES LABELS ui ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_LIST_DIR}/../tests/ui/offscreen-phone.json")
    # The presenter view with two screens (qt/docs/features/presenter-view.md): a laptop and a projector, off-screen
    add_test(NAME PresenterView.ui@2screens COMMAND xqt-ui-tests --gtest_filter=PresenterView.*)
    set_tests_properties(PresenterView.ui@2screens PROPERTIES LABELS ui ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen:configfile=${CMAKE_CURRENT_LIST_DIR}/../tests/ui/offscreen-two-screens.json")

    add_executable(xqt-shell-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/TabsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/QuickNoteTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LinkRewriteTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LinkSuggestionsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/AnnotationsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/ReferenceModeTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/AppServicesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/PagesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/SettingsModelTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/ColorPalettesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/ToolboxModelTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/RecoveryTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/TypstFilesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/ExternalChangesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/SyncConflictsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/FavouritesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/TodosTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/TodoListsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/MemosTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/TagsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryTreeTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/QuickSwitchTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryTestSupport.h
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibrarySearchTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryCoversTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryPlacesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryIndexTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryPacksTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryFilesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryArchiveTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryShareTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryFilterTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryKindsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryFuzzyTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/RecentLibrariesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryHomeTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/LibraryCacheTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/CliTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/ThumbnailsTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/ImageWorkersTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/CanvasMemoryTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/PastedPdfPagesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/PdfOnlyModeTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/TextPdfTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/PdfPrintingTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/CitationLibraryTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/ArxivTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/StickersTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/BuiltinStickersTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/TemplatesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/PageFilesTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/shell/VersionsTest.cpp)
    target_link_libraries(xqt-shell-tests PRIVATE xqt-shell xqt-test-support Qt6::Test GTest::gtest)
    target_compile_definitions(xqt-shell-tests PRIVATE XQT_BUILD_RESOURCE_DIR="${XQT_BUILD_RESOURCE_DIR}")
    target_include_directories(xqt-shell-tests PRIVATE "${TEST_CONFIG_DIR}")
    # The page sketches are drawn at idle priority (ImageWorkers: SCHED_IDLE on Linux), which gets no CPU while every
    # core is busy: with `ctest -j$(nproc)` and the UI tests beside them they waited 20 s and failed (the CI's Ubuntu
    # 22.04 job, 3 of 3 tries). They run alone (RUN_SERIAL), so a core is free for their workers.
    set(XQT_SHELL_IDLE_SUITES "Sketches.*")
    gtest_discover_tests(xqt-shell-tests DISCOVERY_TIMEOUT 30 TEST_FILTER "${XQT_SHELL_IDLE_SUITES}"
        PROPERTIES LABELS shell ENVIRONMENT "QT_QPA_PLATFORM=offscreen" RUN_SERIAL TRUE)
    gtest_discover_tests(xqt-shell-tests DISCOVERY_TIMEOUT 30 TEST_FILTER "-${XQT_SHELL_IDLE_SUITES}"
        PROPERTIES LABELS shell ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
