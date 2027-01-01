# Git in the library (qt/docs/features/git.md): xqt-git, a repository without a window, over libgit2. XQT_GIT=OFF builds the
# app without it.
include(${CMAKE_CURRENT_LIST_DIR}/XqtLibgit2.cmake)
if(NOT XQT_HAVE_GIT)
    return()
endif()

add_library(xqt-git STATIC
    ${CMAKE_CURRENT_LIST_DIR}/../src/git/GitHttp.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/git/GitHttp.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/git/GitLfs.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/git/GitLfs.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/git/GitRepo.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/git/GitRepo.cpp)
target_include_directories(xqt-git PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src")
target_link_libraries(xqt-git PUBLIC Qt6::Core PRIVATE Qt6::Network xqt::libgit2)
set_target_properties(xqt-git PROPERTIES AUTOMOC ON)

if(XQT_BUILD_TESTS)
    add_executable(xqt-git-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/git/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/git/GitServer.h
        ${CMAKE_CURRENT_LIST_DIR}/../tests/git/GitRepoTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/git/GitSyncTest.cpp)
    target_link_libraries(xqt-git-tests PRIVATE xqt-git xqt::libgit2 Qt6::Test GTest::gtest)
    target_compile_definitions(xqt-git-tests PRIVATE XQT_GIT_SERVER="${CMAKE_CURRENT_LIST_DIR}/../tests/git/server.py")
    gtest_discover_tests(xqt-git-tests DISCOVERY_TIMEOUT 30 PROPERTIES LABELS git ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
