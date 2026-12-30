# The calculator (qt/docs/features/calculator.md): xqt-calc, its formula and keys and its engine (libqalculate). Without
# GMP, MPFR and libxml2 the app is built without it (XQT_HAVE_QALCULATE off).
include(${CMAKE_CURRENT_LIST_DIR}/XqtQalculate.cmake)
if(NOT XQT_HAVE_QALCULATE)
    return()
endif()

add_library(xqt-calc STATIC
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcFormula.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcFormula.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcSymbols.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcSymbols.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcReader.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcReader.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcIntegral.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcIntegral.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcEngine.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcEngine.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcCell.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcCell.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcSheet.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcSheet.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcSession.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcSession.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcPro.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/CalcPro.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/Calculator.h
    ${CMAKE_CURRENT_LIST_DIR}/../src/calc/Calculator.cpp)
target_include_directories(xqt-calc PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src/calc")
target_include_directories(xqt-calc SYSTEM PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../3rdparty/boost-math/include")
target_link_libraries(xqt-calc PUBLIC Qt6::Gui PRIVATE xqt::qalculate)
set_target_properties(xqt-calc PROPERTIES AUTOMOC ON)

if(XQT_BUILD_TESTS)
    add_executable(xqt-calc-tests
        ${CMAKE_CURRENT_LIST_DIR}/../tests/calc/main.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/calc/CalcCellTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/calc/CalcFormulaTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/calc/CalcIntegralTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/calc/CalcProTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/calc/CalcReaderTest.cpp
        ${CMAKE_CURRENT_LIST_DIR}/../tests/calc/CalculatorTest.cpp)
    target_link_libraries(xqt-calc-tests PRIVATE xqt-calc xqt-markdown GTest::gtest Qt6::Test)
    gtest_discover_tests(xqt-calc-tests DISCOVERY_TIMEOUT 30 PROPERTIES LABELS calc
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
