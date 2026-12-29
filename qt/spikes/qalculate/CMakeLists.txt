# A trial (qt/docs/features/calculator.md): does libqalculate build and calculate here? On its own, without the app:
#   cmake -S qt/spikes/qalculate -B build-qalc -G Ninja && cmake --build build-qalc && build-qalc/qalc-probe
cmake_minimum_required(VERSION 3.22)
project(qalc-probe C CXX)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
include(../../cmake/XqtQalculate.cmake)
if(NOT XQT_HAVE_QALCULATE)
    message(FATAL_ERROR "libqalculate cannot be built here")
endif()
add_executable(qalc-probe probe.cpp)
target_link_libraries(qalc-probe PRIVATE xqt::qalculate)
